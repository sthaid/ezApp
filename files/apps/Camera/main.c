#include "apps/Camera/common.h"

// Possible Future Improvements:
// - backup photos to cloud storage

// TEST mode will create MAX_PHOTOS test photo files; all the same photo.
//
// The purpose is to test the worst case, verifying:
// - the Camera app work properly
// - ezbackup and ezrestore function correctly
//
// To use TEST mode:
// - #define TEST
// - mv photos photos_sv
// - ensure photos_sv has 0000001.jpg and 000001.meta; this is the 
//    template photo that is replicated to populate the photos dir with
//    MAX_PHOTOS
// - mkdir photos
// - run the Camera app to create the test photos
// - verify test photos have been created.
// - comment out #define TEST, and run/test the Camera app

//#define TEST

// prototypes
int init(void);
int create_test_photos(void);
void cleanup(void);

// -----------------  MAIN  ------------------------------------------
    
int main(int argc, char **argv)
{
    // verify arg count
    if (argc != 2) {
        printf("E %s: argc=%d is not 2\n", "Camera", argc);
        return 1;
    }

    // save args
    progname = argv[0];
    data_dir = argv[1];
    printf("I %s: starting, data_dir=%s\n", progname, data_dir);

    // initialize
    int rc = init();
    if (rc != 0) {
        printf("E %s: init failed\n", progname);
        return 1;
    }

    // runtime
    while (!end_program) {
        switch (mode) {
        case MODE_CAMERA:
            camera();
            break;
        case MODE_GALLERY_VIEW:
            gallery();
            break;
        case MODE_LOCATION_VIEW:
            location();
            break;
        default:
            printf("E %s: invalid mode %d\n", progname, mode);
            end_program = 1;
        }
    }

    // cleanup and terminate
    cleanup();
    printf("I %s: terminating\n", progname);
    return 0;
}

int init(void)
{
    int         num, cnt;
    char        cmd[200], s[100], metadata_filename[100];
    FILE       *fp;
    metadata_t *md;
    long        t_start;

    // start in camera mode
    mode = MODE_CAMERA;

    // init global variable photos_dir
    sprintf(photos_dir, "%s/photos", data_dir);

#ifdef TEST
    // if TEST mode enabled then create MAX_PHOTOS-1 test photos
    int rc = create_test_photos();
    if (rc != 0) {
        return -1;
    }
#endif

    // initialize the photos array using sorted list of jpg 
    // files that are in the photos dir
    t_start = util_microsec_timer();
    sprintf(cmd, "find %s -type f -name \"*.jpg\" | sort", photos_dir);
    fp = popen(cmd, "r");
    while (fgets(s, sizeof(s), fp) != NULL) {
        // if photos array is full then break
        if (max_photos == MAX_PHOTOS) {
            printf("E %s: photos array is full\n", progname);
            break;
        }

        // extract the photo number from the pathname strings provided by the find cmd
        cnt = sscanf(s, "apps/Camera/photos/%d.jpg", &num);
        if (cnt != 1) {
            printf("E %s: failed to extract photo num from '%s'\n", progname, s);
            continue;
        }

        // map the metadata file for this photo number
        sprintf(metadata_filename, "%06d.meta", num);
        md = util_map_file(photos_dir, metadata_filename, sizeof(metadata_t), true, NULL);
        if (md == NULL) {
            printf("E %s: skipping photo %d, failed to mmap %s\n", progname, num, metadata_filename);
            continue;
        }

        // validate metadata file magic number
        if (md->magic != METADATA_MAGIC) {
            printf("E %s: skipping photo %d, invalid metadata magix 0x%x\n", progname, num, md->magic);
            util_unmap_file(md, sizeof(metadata_t));
            continue;
        }

        // add entry to photos array
        photos[max_photos].num = num;
        photos[max_photos].md = md;
        max_photos++;
    }
    pclose(fp);

    printf("I %s: init complete, max_photos = %d  duration = %ld ms\n", 
          progname, max_photos, (util_microsec_timer() - t_start) / 1000);
    return 0;
}

#ifdef TEST
int create_test_photos(void)
{
    void       *jpg;
    metadata_t *md;
    int         i, jpg_len, md_len, num_files;
    char        filename[100];
    FILE       *fp;

    // read 000001.jpg/000001 from photos_sv dir
    jpg = util_read_file("apps/Camera/photos_sv", "000001.jpg", &jpg_len);
    md = util_read_file("apps/Camera/photos_sv", "000001.meta", &md_len);
    if (jpg == NULL || md == NULL) {
        printf("E %s: failed to read basis test files\n", progname);
        free(jpg);
        free(md);
        return -1;
    }
    printf("I %s: jpg_len = %d md_len = %d\n", progname, jpg_len, md_len);

    // sanity check that there are no files in the photos dir
    num_files = -1;
    fp = popen("/bin/ls -1 apps/Camera/photos | wc", "r");
    fscanf(fp, "%d", &num_files);
    pclose(fp);
    if (num_files != 0) {
        printf("E %s: num_files=%d should be 0, failing\n", progname, num_files);
        free(jpg);
        free(md);
        return -1;
    }

    // loop over MAX_PHOTOS, creating test photos
    for (i = 1; i < MAX_PHOTOS; i++) {
        sprintf(filename, "%06d.jpg", i);
        util_write_file(photos_dir, filename, jpg, jpg_len);

        md->num = i;
        sprintf(filename, "%06d.meta", i);
        util_write_file(photos_dir, filename, md, md_len);
    }

    // free memory allocated
    free(jpg);
    free(md);
    return 0;
}
#endif

void cleanup(void)
{
    // unmap the metadata files
    for (int i = 0; i < max_photos; i++) {
        if (photos[i].md == NULL) {
            printf("E %s: photos[%d].md is NULL\n", progname, i);
            continue;
        }
        util_unmap_file(photos[i].md, sizeof(metadata_t));
        photos[i].md = NULL;
    }
}

