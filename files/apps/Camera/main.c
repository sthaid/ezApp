#include "apps/Camera/common.h"

// -----------------  MAIN  ------------------------------------------
    
int main(int argc, char **argv)
{
    int rc;

    // verify arg count
    if (argc != 2) {
        printf("E %s: argc=%d is not 2\n", "Camera", argc);
        return 1;
    }

    // save args
    progname = argv[0];
    data_dir = argv[1];
    printf("I %s: starting, data_dir=%s\n", progname, data_dir);

    // start in camera mode
    mode = MODE_CAMERA;
    
    // init photo.c
    rc = photo_init();
    if (rc != 0) {
        printf("E %s: photo_init failed\n", progname);
        return 1;
    }

    // runtime
    while (!end_program) {
        switch (mode) {
        case MODE_CAMERA:
            camera();
            break;
        case MODE_GALLERY:
            gallery();
            break;
        case MODE_LOCATION:
            location();
            break;
        default:
            printf("E %s: invalid mode %d\n", progname, mode);
            end_program = 1;
        }
    }

    // cleanup photo.c
    photo_cleanup();

    // terminate
    printf("I %s: terminating\n", progname);
    return 0;
}

