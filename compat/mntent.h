#pragma once
#include <stdio.h>
#define MOUNTED ""
struct mntent { char *mnt_fsname, *mnt_dir, *mnt_type, *mnt_opts; int mnt_freq, mnt_passno; };
#ifdef __cplusplus
extern "C" {
#endif
FILE* setmntent(const char*, const char*); struct mntent* getmntent(FILE*); int endmntent(FILE*);
#ifdef __cplusplus
}
#endif
