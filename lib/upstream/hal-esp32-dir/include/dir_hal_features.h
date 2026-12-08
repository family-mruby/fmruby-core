/*
** dir_hal_features.h - what Family mruby's dir HAL (dir_hal.c beside this
** include/ directory) implements
**
** mruby-dir's include/dir_hal.h reads this before it declares anything (mruby
** 7a7311170). A macro defined here guards the prototype there, the
** implementation in dir_hal.c and the method definition in mruby-dir's src/.
**
** All three are declared: dir_hal.c implements them as calls that fail with
** ENOSYS (the ESP-IDF VFS and the file HAL have no seekdir, telldir or
** chroot), so Dir#seek, Dir#tell and Dir.chroot stay defined and raise, as
** they did before the header existed. Used by the ESP32 builds (CMake and the
** rake libmruby) and, through hal-dir-fmrb, by the native build.
*/

#ifndef MRUBY_DIR_HAL_FEATURES_H
#define MRUBY_DIR_HAL_FEATURES_H

#define MRB_HAL_DIR_HAS_SEEK
#define MRB_HAL_DIR_HAS_TELL
#define MRB_HAL_DIR_HAS_CHROOT

#endif /* MRUBY_DIR_HAL_FEATURES_H */
