/*
 * This file is part of the MicroPython project, http://micropython.org/
 *
 * The MIT License (MIT)
 *
 * Copyright (c) 2017-2018 Damien P. George
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include "py/runtime.h"
#include "py/mperrno.h"
#include "py/mphal.h"
#include "py/mpthread.h"
#include "extmod/vfs.h"
#include "extmod/vfs_posix.h"

#if MICROPY_VFS_POSIX

#if !MICROPY_ENABLE_FINALISER
#error "MICROPY_VFS_POSIX requires MICROPY_ENABLE_FINALISER"
#endif

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>
#ifdef _MSC_VER
#include <direct.h> // For mkdir etc.
#endif
#ifdef _WIN32
#include <windows.h>
#endif

// CIRCUITPY-CHANGE: mp_obj_vfs_posix_t is in vfs_posix.h.
#if defined(CIRCUITPY_FILESYSTEM_POSIX) && CIRCUITPY_FILESYSTEM_POSIX
#include <ctype.h>
#include <limits.h>
#include <stdlib.h>
#include "supervisor/filesystem.h"
#endif

// CIRCUITPY-CHANGE: a supervisor's directory is the program's whole filesystem. A path is made
// absolute (a relative one against the working directory) and its "." and ".." resolved; one
// that leads above the root, or through a link out of it, is refused as missing.
#if defined(CIRCUITPY_FILESYSTEM_POSIX) && CIRCUITPY_FILESYSTEM_POSIX
#ifdef _WIN32
#define VFS_POSIX_SEP(c) ((c) == '/' || (c) == '\\')
#else
#define VFS_POSIX_SEP(c) ((c) == '/')
#endif
#define VFS_POSIX_REAL_MAX (4096)

// The first n characters of a and b name the same path (Windows: any case, either separator).
static bool vfs_posix_same(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        char x = a[i], y = b[i];
        #ifdef _WIN32
        x = VFS_POSIX_SEP(x) ? '/' : (char)tolower((unsigned char)x);
        y = VFS_POSIX_SEP(y) ? '/' : (char)tolower((unsigned char)y);
        #endif
        if (x != y) {
            return false;
        }
    }
    return true;
}

// path with its links resolved, false when it does not exist.
static bool vfs_posix_real(const char *path, char *out, size_t len) {
    #ifdef _WIN32
    HANDLE h = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD n = GetFinalPathNameByHandleA(h, out, (DWORD)len, FILE_NAME_NORMALIZED);
    CloseHandle(h);
    return n > 0 && n < len;
    #else
    char buf[PATH_MAX];
    if (realpath(path, buf) == NULL || strlen(buf) >= len) {
        return false;
    }
    strcpy(out, buf);
    return true;
    #endif
}

bool mp_vfs_posix_inside(const char *root, size_t root_len, const char *path) {
    static char work[VFS_POSIX_REAL_MAX];
    static char real_root[VFS_POSIX_REAL_MAX];
    static char real_path[VFS_POSIX_REAL_MAX];
    size_t n = strlen(path);
    if (root_len >= sizeof(work) || n >= sizeof(work)) {
        return false;
    }
    memcpy(work, root, root_len);
    work[root_len] = '\0';
    if (!vfs_posix_real(work, real_root, sizeof(real_root))) {
        return true;
    }
    strcpy(work, path);
    // A path not there yet (a new file): the nearest directory of it that is.
    while (!vfs_posix_real(work, real_path, sizeof(real_path))) {
        // There but not resolved: a link that leads nowhere, which a write would follow.
        #ifdef _WIN32
        if (GetFileAttributesA(work) != INVALID_FILE_ATTRIBUTES
            || (GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND)) {
            return false;
        }
        #else
        struct stat st;
        if (lstat(work, &st) == 0) {
            return false;
        }
        #endif
        while (n > root_len && !VFS_POSIX_SEP(work[n - 1])) {
            n--;
        }
        if (n <= root_len) {
            return true;
        }
        work[--n] = '\0';
    }
    size_t r = strlen(real_root);
    bool ends_in_sep = r > 0 && VFS_POSIX_SEP(real_root[r - 1]);   // "/" or "C:\\"
    return vfs_posix_same(real_path, real_root, r)
           && (ends_in_sep || real_path[r] == '\0' || VFS_POSIX_SEP(real_path[r]));
}

// The host path of path in self->root's buffer, NULL when it leaves the root.
static const char *vfs_posix_confine(mp_obj_vfs_posix_t *self, const char *path) {
    size_t root_n = self->root_len - 1;
    vstr_t *v = &self->root;
    v->len = root_n;
    const char *parts[2] = { "", path };
    char cwd[VFS_POSIX_REAL_MAX];
    if (!VFS_POSIX_SEP(path[0]) && getcwd(cwd, sizeof(cwd)) != NULL) {
        if (vfs_posix_same(cwd, v->buf, root_n) && (cwd[root_n] == '\0' || VFS_POSIX_SEP(cwd[root_n]))) {
            parts[0] = cwd + root_n;
        } else {
            // getcwd() gives the root with its links resolved (macOS: /var is /private/var).
            static char real_root[VFS_POSIX_REAL_MAX];
            char root[VFS_POSIX_REAL_MAX];
            size_t r;
            if (root_n < sizeof(root)) {
                memcpy(root, v->buf, root_n);
                root[root_n] = '\0';
                if (vfs_posix_real(root, real_root, sizeof(real_root)) && (r = strlen(real_root)) > 0
                    && vfs_posix_same(cwd, real_root, r) && (cwd[r] == '\0' || VFS_POSIX_SEP(cwd[r]))) {
                    parts[0] = cwd + r;
                }
            }
        }
    }
    for (int i = 0; i < 2; i++) {
        const char *p = parts[i];
        while (*p != '\0') {
            while (VFS_POSIX_SEP(*p)) {
                p++;
            }
            const char *start = p;
            while (*p != '\0' && !VFS_POSIX_SEP(*p)) {
                p++;
            }
            size_t n = p - start;
            if (n == 0 || (n == 1 && start[0] == '.')) {
                continue;
            }
            if (n == 2 && start[0] == '.' && start[1] == '.') {
                if (v->len <= root_n) {
                    return NULL;
                }
                while (v->len > root_n && v->buf[v->len - 1] != '/') {
                    v->len--;
                }
                v->len--;
                continue;
            }
            #ifdef _WIN32
            if (memchr(start, ':', n) != NULL) {
                return NULL;
            }
            #endif
            vstr_add_char(v, '/');
            vstr_add_strn(v, start, n);
        }
    }
    if (v->len == root_n) {
        vstr_add_char(v, '/');
    }
    const char *full = vstr_null_terminated_str(v);
    return mp_vfs_posix_inside(v->buf, root_n, full) ? full : NULL;
}
#endif

static const char *vfs_posix_get_path_str(mp_obj_vfs_posix_t *self, mp_obj_t path) {
    const char *path_str = mp_obj_str_get_str(path);
    // CIRCUITPY-CHANGE: confined to the root.
    #if defined(CIRCUITPY_FILESYSTEM_POSIX) && CIRCUITPY_FILESYSTEM_POSIX
    if (self->root_len != 0 && supervisor_filesystem_posix_confined()) {
        const char *full = vfs_posix_confine(self, path_str);
        if (full == NULL) {
            supervisor_filesystem_posix_refused(path_str);
            mp_raise_OSError(MP_ENOENT);
        }
        return full;
    }
    #endif
    if (self->root_len == 0 || path_str[0] != '/') {
        return path_str;
    } else {
        self->root.len = self->root_len - 1;
        vstr_add_str(&self->root, path_str);
        return vstr_null_terminated_str(&self->root);
    }
}

static mp_obj_t vfs_posix_get_path_obj(mp_obj_vfs_posix_t *self, mp_obj_t path) {
    // CIRCUITPY-CHANGE: confined to the root.
    #if defined(CIRCUITPY_FILESYSTEM_POSIX) && CIRCUITPY_FILESYSTEM_POSIX
    if (self->root_len != 0 && supervisor_filesystem_posix_confined()) {
        return mp_obj_new_str_from_cstr(vfs_posix_get_path_str(self, path));
    }
    #endif
    const char *path_str = mp_obj_str_get_str(path);
    if (self->root_len == 0 || path_str[0] != '/') {
        return path;
    } else {
        self->root.len = self->root_len - 1;
        vstr_add_str(&self->root, path_str);
        return mp_obj_new_str(self->root.buf, self->root.len);
    }
}

static mp_obj_t vfs_posix_fun1_helper(mp_obj_t self_in, mp_obj_t path_in, int (*f)(const char *)) {
    mp_obj_vfs_posix_t *self = MP_OBJ_TO_PTR(self_in);
    int ret = f(vfs_posix_get_path_str(self, path_in));
    if (ret != 0) {
        mp_raise_OSError(errno);
    }
    return mp_const_none;
}

static mp_import_stat_t mp_vfs_posix_import_stat(void *self_in, const char *path) {
    mp_obj_vfs_posix_t *self = self_in;
    // CIRCUITPY-CHANGE: a relative path is the working directory's, as in vfs_posix_get_path_str.
    #if defined(CIRCUITPY_FILESYSTEM_POSIX) && CIRCUITPY_FILESYSTEM_POSIX
    if (self->root_len != 0 && supervisor_filesystem_posix_confined()) {
        const char *full = vfs_posix_confine(self, path);
        if (full == NULL) {
            supervisor_filesystem_posix_refused(path);
            return MP_IMPORT_STAT_NO_EXIST;
        }
        path = full;
    } else
    #endif
    if (self->root_len != 0 && path[0] == '/') {
        self->root.len = self->root_len - 1;
        vstr_add_str(&self->root, path);
        path = vstr_null_terminated_str(&self->root);
    }
    struct stat st;
    if (stat(path, &st) == 0) {
        if (S_ISDIR(st.st_mode)) {
            return MP_IMPORT_STAT_DIR;
        } else if (S_ISREG(st.st_mode)) {
            return MP_IMPORT_STAT_FILE;
        }
    }
    return MP_IMPORT_STAT_NO_EXIST;
}

static mp_obj_t vfs_posix_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *args) {
    mp_arg_check_num(n_args, n_kw, 0, 1, false);
    // CIRCUITPY-CHANGE: a new one (type(storage.getmount("/"))()) would reach the whole host.
    #if defined(CIRCUITPY_FILESYSTEM_POSIX) && CIRCUITPY_FILESYSTEM_POSIX
    if (supervisor_filesystem_posix_confined()) {
        mp_raise_OSError(MP_EPERM);
    }
    #endif

    mp_obj_vfs_posix_t *vfs = mp_obj_malloc(mp_obj_vfs_posix_t, type);
    // CIRCUITPY-CHANGE
    #if defined(CIRCUITPY_FILESYSTEM_POSIX) && CIRCUITPY_FILESYSTEM_POSIX
    memset(&vfs->blockdev, 0, sizeof(vfs->blockdev));
    #endif
    vstr_init(&vfs->root, 0);
    if (n_args == 1) {
        const char *root = mp_obj_str_get_str(args[0]);
        // if the root is relative, make it absolute, otherwise we'll get confused by chdir
        #ifdef _WIN32
        char buf[MICROPY_ALLOC_PATH_MAX + 1];
        DWORD result = GetFullPathNameA(root, sizeof(buf), buf, NULL);
        if (result > 0 && result < sizeof(buf)) {
            vstr_add_str(&vfs->root, buf);
        } else {
            mp_raise_OSError(GetLastError());
        }
        #else
        if (root[0] != '\0' && root[0] != '/') {
            char buf[MICROPY_ALLOC_PATH_MAX + 1];
            const char *cwd = getcwd(buf, sizeof(buf));
            if (cwd == NULL) {
                mp_raise_OSError(errno);
            }
            vstr_add_str(&vfs->root, cwd);
            vstr_add_char(&vfs->root, '/');
        }
        vstr_add_str(&vfs->root, root);
        #endif
        vstr_add_char(&vfs->root, '/');
    }
    vfs->root_len = vfs->root.len;
    vfs->readonly = !MICROPY_VFS_POSIX_WRITABLE;

    return MP_OBJ_FROM_PTR(vfs);
}

static mp_obj_t vfs_posix_mount(mp_obj_t self_in, mp_obj_t readonly, mp_obj_t mkfs) {
    mp_obj_vfs_posix_t *self = MP_OBJ_TO_PTR(self_in);
    if (mp_obj_is_true(readonly)) {
        self->readonly = true;
    }
    if (mp_obj_is_true(mkfs)) {
        mp_raise_OSError(MP_EPERM);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_3(vfs_posix_mount_obj, vfs_posix_mount);

static mp_obj_t vfs_posix_umount(mp_obj_t self_in) {
    (void)self_in;
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(vfs_posix_umount_obj, vfs_posix_umount);

// CIRCUITPY-CHANGE
#if defined(CIRCUITPY_FILESYSTEM_POSIX) && CIRCUITPY_FILESYSTEM_POSIX
void mp_vfs_posix_init_static(mp_obj_vfs_posix_t *vfs, const char *root, char *buf, size_t buf_len) {
    memset(vfs, 0, sizeof(*vfs));
    vfs->base.type = &mp_type_vfs_posix;
    vstr_init_fixed_buf(&vfs->root, buf_len, buf);
    vstr_add_str(&vfs->root, root);
    if (vfs->root.len == 0 || vfs->root.buf[vfs->root.len - 1] != '/') {
        vstr_add_char(&vfs->root, '/');
    }
    vfs->root_len = vfs->root.len;
    vfs->readonly = !MICROPY_VFS_POSIX_WRITABLE;
}
#endif

static inline bool vfs_posix_is_readonly(mp_obj_vfs_posix_t *self) {
    // CIRCUITPY-CHANGE: a supervisor-managed directory follows the same write protection as a
    // FAT CIRCUITPY (read-only to Python while the host owns it, unless remounted).
    #if defined(CIRCUITPY_FILESYSTEM_POSIX) && CIRCUITPY_FILESYSTEM_POSIX
    if (!filesystem_is_writable_by_python((supervisor_vfs_t *)self)) {
        return true;
    }
    #endif
    return !MICROPY_VFS_POSIX_WRITABLE || self->readonly;
}

static void vfs_posix_require_writable(mp_obj_t self_in) {
    mp_obj_vfs_posix_t *self = MP_OBJ_TO_PTR(self_in);
    if (vfs_posix_is_readonly(self)) {
        mp_raise_OSError(MP_EROFS);
    }
}

static mp_obj_t vfs_posix_open(mp_obj_t self_in, mp_obj_t path_in, mp_obj_t mode_in) {
    mp_obj_vfs_posix_t *self = MP_OBJ_TO_PTR(self_in);
    const char *mode = mp_obj_str_get_str(mode_in);
    if (vfs_posix_is_readonly(self)
        && (strchr(mode, 'w') != NULL || strchr(mode, 'a') != NULL || strchr(mode, '+') != NULL)) {
        mp_raise_OSError(MP_EROFS);
    }
    if (!mp_obj_is_small_int(path_in)) {
        path_in = vfs_posix_get_path_obj(self, path_in);
    }
    return mp_vfs_posix_file_open(&mp_type_vfs_posix_textio, path_in, mode_in);
}
static MP_DEFINE_CONST_FUN_OBJ_3(vfs_posix_open_obj, vfs_posix_open);

static mp_obj_t vfs_posix_chdir(mp_obj_t self_in, mp_obj_t path_in) {
    return vfs_posix_fun1_helper(self_in, path_in, chdir);
}
static MP_DEFINE_CONST_FUN_OBJ_2(vfs_posix_chdir_obj, vfs_posix_chdir);

static mp_obj_t vfs_posix_getcwd(mp_obj_t self_in) {
    mp_obj_vfs_posix_t *self = MP_OBJ_TO_PTR(self_in);
    char buf[MICROPY_ALLOC_PATH_MAX + 1];
    const char *ret = getcwd(buf, sizeof(buf));
    if (ret == NULL) {
        mp_raise_OSError(errno);
    }
    if (self->root_len > 0) {
        ret += self->root_len - 1;
        #ifdef _WIN32
        if (*ret == '\\') {
            *(char *)ret = '/';
        }
        #endif
    }
    return mp_obj_new_str_from_cstr(ret);
}
static MP_DEFINE_CONST_FUN_OBJ_1(vfs_posix_getcwd_obj, vfs_posix_getcwd);

typedef struct _vfs_posix_ilistdir_it_t {
    mp_obj_base_t base;
    mp_fun_1_t iternext;
    mp_fun_1_t finaliser;
    bool is_str;
    DIR *dir;
} vfs_posix_ilistdir_it_t;

static mp_obj_t vfs_posix_ilistdir_it_iternext(mp_obj_t self_in) {
    vfs_posix_ilistdir_it_t *self = MP_OBJ_TO_PTR(self_in);

    if (self->dir == NULL) {
        return MP_OBJ_STOP_ITERATION;
    }

    for (;;) {
        MP_THREAD_GIL_EXIT();
        struct dirent *dirent = readdir(self->dir);
        if (dirent == NULL) {
            closedir(self->dir);
            MP_THREAD_GIL_ENTER();
            self->dir = NULL;
            return MP_OBJ_STOP_ITERATION;
        }
        MP_THREAD_GIL_ENTER();
        const char *fn = dirent->d_name;

        if (fn[0] == '.' && (fn[1] == 0 || (fn[1] == '.' && fn[2] == 0))) {
            // skip . and ..
            continue;
        }

        // make 3-tuple with info about this entry
        mp_obj_tuple_t *t = MP_OBJ_TO_PTR(mp_obj_new_tuple(3, NULL));

        if (self->is_str) {
            t->items[0] = mp_obj_new_str_from_cstr(fn);
        } else {
            t->items[0] = mp_obj_new_bytes((const byte *)fn, strlen(fn));
        }

        #ifdef _DIRENT_HAVE_D_TYPE
        #ifdef DTTOIF
        t->items[1] = MP_OBJ_NEW_SMALL_INT(DTTOIF(dirent->d_type));
        #else
        if (dirent->d_type == DT_DIR) {
            t->items[1] = MP_OBJ_NEW_SMALL_INT(MP_S_IFDIR);
        } else if (dirent->d_type == DT_REG) {
            t->items[1] = MP_OBJ_NEW_SMALL_INT(MP_S_IFREG);
        } else {
            t->items[1] = MP_OBJ_NEW_SMALL_INT(dirent->d_type);
        }
        #endif
        #else
        // DT_UNKNOWN should have 0 value on any reasonable system
        t->items[1] = MP_OBJ_NEW_SMALL_INT(0);
        #endif

        #ifdef _DIRENT_HAVE_D_INO
        t->items[2] = MP_OBJ_NEW_SMALL_INT(dirent->d_ino);
        #else
        t->items[2] = MP_OBJ_NEW_SMALL_INT(0);
        #endif

        return MP_OBJ_FROM_PTR(t);
    }
}

static mp_obj_t vfs_posix_ilistdir_it_del(mp_obj_t self_in) {
    vfs_posix_ilistdir_it_t *self = MP_OBJ_TO_PTR(self_in);
    if (self->dir != NULL) {
        MP_THREAD_GIL_EXIT();
        closedir(self->dir);
        MP_THREAD_GIL_ENTER();
    }
    return mp_const_none;
}

static mp_obj_t vfs_posix_ilistdir(mp_obj_t self_in, mp_obj_t path_in) {
    mp_obj_vfs_posix_t *self = MP_OBJ_TO_PTR(self_in);
    vfs_posix_ilistdir_it_t *iter = mp_obj_malloc_with_finaliser(vfs_posix_ilistdir_it_t, &mp_type_polymorph_iter_with_finaliser);
    iter->iternext = vfs_posix_ilistdir_it_iternext;
    iter->finaliser = vfs_posix_ilistdir_it_del;
    iter->is_str = mp_obj_get_type(path_in) == &mp_type_str;
    const char *path = vfs_posix_get_path_str(self, path_in);
    if (path[0] == '\0') {
        path = ".";
    }
    MP_THREAD_GIL_EXIT();
    iter->dir = opendir(path);
    MP_THREAD_GIL_ENTER();
    if (iter->dir == NULL) {
        mp_raise_OSError(errno);
    }
    return MP_OBJ_FROM_PTR(iter);
}
static MP_DEFINE_CONST_FUN_OBJ_2(vfs_posix_ilistdir_obj, vfs_posix_ilistdir);

typedef struct _mp_obj_listdir_t {
    mp_obj_base_t base;
    mp_fun_1_t iternext;
    DIR *dir;
} mp_obj_listdir_t;

static mp_obj_t vfs_posix_mkdir(mp_obj_t self_in, mp_obj_t path_in) {
    vfs_posix_require_writable(self_in);
    mp_obj_vfs_posix_t *self = MP_OBJ_TO_PTR(self_in);
    const char *path = vfs_posix_get_path_str(self, path_in);
    MP_THREAD_GIL_EXIT();
    #ifdef _WIN32
    int ret = mkdir(path);
    #else
    int ret = mkdir(path, 0777);
    #endif
    MP_THREAD_GIL_ENTER();
    if (ret != 0) {
        mp_raise_OSError(errno);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(vfs_posix_mkdir_obj, vfs_posix_mkdir);

static mp_obj_t vfs_posix_remove(mp_obj_t self_in, mp_obj_t path_in) {
    vfs_posix_require_writable(self_in);
    return vfs_posix_fun1_helper(self_in, path_in, unlink);
}
static MP_DEFINE_CONST_FUN_OBJ_2(vfs_posix_remove_obj, vfs_posix_remove);

static mp_obj_t vfs_posix_rename(mp_obj_t self_in, mp_obj_t old_path_in, mp_obj_t new_path_in) {
    vfs_posix_require_writable(self_in);
    mp_obj_vfs_posix_t *self = MP_OBJ_TO_PTR(self_in);
    const char *old_path = vfs_posix_get_path_str(self, old_path_in);
    size_t old_path_len = strlen(old_path) + 1;
    char *old_path_copy = m_new(char, old_path_len);
    memcpy(old_path_copy, old_path, old_path_len);
    const char *new_path = vfs_posix_get_path_str(self, new_path_in);
    MP_THREAD_GIL_EXIT();
    int ret = rename(old_path_copy, new_path);
    MP_THREAD_GIL_ENTER();
    m_del(char, old_path_copy, old_path_len);
    if (ret != 0) {
        mp_raise_OSError(errno);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_3(vfs_posix_rename_obj, vfs_posix_rename);

static mp_obj_t vfs_posix_rmdir(mp_obj_t self_in, mp_obj_t path_in) {
    vfs_posix_require_writable(self_in);
    return vfs_posix_fun1_helper(self_in, path_in, rmdir);
}
static MP_DEFINE_CONST_FUN_OBJ_2(vfs_posix_rmdir_obj, vfs_posix_rmdir);

static mp_obj_t vfs_posix_stat(mp_obj_t self_in, mp_obj_t path_in) {
    mp_obj_vfs_posix_t *self = MP_OBJ_TO_PTR(self_in);
    struct stat sb;
    const char *path = vfs_posix_get_path_str(self, path_in);
    int ret;
    MP_HAL_RETRY_SYSCALL(ret, stat(path, &sb), mp_raise_OSError(err));
    mp_obj_tuple_t *t = MP_OBJ_TO_PTR(mp_obj_new_tuple(10, NULL));
    t->items[0] = MP_OBJ_NEW_SMALL_INT(sb.st_mode);
    t->items[1] = mp_obj_new_int_from_uint(sb.st_ino);
    t->items[2] = mp_obj_new_int_from_uint(sb.st_dev);
    t->items[3] = mp_obj_new_int_from_uint(sb.st_nlink);
    t->items[4] = mp_obj_new_int_from_uint(sb.st_uid);
    t->items[5] = mp_obj_new_int_from_uint(sb.st_gid);
    t->items[6] = mp_obj_new_int_from_uint(sb.st_size);
    t->items[7] = mp_obj_new_int_from_uint(sb.st_atime);
    t->items[8] = mp_obj_new_int_from_uint(sb.st_mtime);
    t->items[9] = mp_obj_new_int_from_uint(sb.st_ctime);
    return MP_OBJ_FROM_PTR(t);
}
static MP_DEFINE_CONST_FUN_OBJ_2(vfs_posix_stat_obj, vfs_posix_stat);

#if MICROPY_PY_OS_STATVFS

#ifdef __ANDROID__
#define USE_STATFS 1
// CIRCUITPY-CHANGE: CircuitPython builds with -Wundef.
#else
#define USE_STATFS 0
#endif

#if USE_STATFS
#include <sys/vfs.h>
#define STRUCT_STATVFS struct statfs
#define STATVFS statfs
#define F_FAVAIL sb.f_ffree
#define F_NAMEMAX sb.f_namelen
#define F_FLAG sb.f_flags
#else
#include <sys/statvfs.h>
#define STRUCT_STATVFS struct statvfs
#define STATVFS statvfs
#define F_FAVAIL sb.f_favail
#define F_NAMEMAX sb.f_namemax
#define F_FLAG sb.f_flag
#endif

static mp_obj_t vfs_posix_statvfs(mp_obj_t self_in, mp_obj_t path_in) {
    mp_obj_vfs_posix_t *self = MP_OBJ_TO_PTR(self_in);
    STRUCT_STATVFS sb;
    const char *path = vfs_posix_get_path_str(self, path_in);
    int ret;
    MP_HAL_RETRY_SYSCALL(ret, STATVFS(path, &sb), mp_raise_OSError(err));
    mp_obj_tuple_t *t = MP_OBJ_TO_PTR(mp_obj_new_tuple(10, NULL));
    t->items[0] = MP_OBJ_NEW_SMALL_INT(sb.f_bsize);
    t->items[1] = MP_OBJ_NEW_SMALL_INT(sb.f_frsize);
    t->items[2] = MP_OBJ_NEW_SMALL_INT(sb.f_blocks);
    t->items[3] = MP_OBJ_NEW_SMALL_INT(sb.f_bfree);
    t->items[4] = MP_OBJ_NEW_SMALL_INT(sb.f_bavail);
    t->items[5] = MP_OBJ_NEW_SMALL_INT(sb.f_files);
    t->items[6] = MP_OBJ_NEW_SMALL_INT(sb.f_ffree);
    t->items[7] = MP_OBJ_NEW_SMALL_INT(F_FAVAIL);
    t->items[8] = MP_OBJ_NEW_SMALL_INT(F_FLAG);
    t->items[9] = MP_OBJ_NEW_SMALL_INT(F_NAMEMAX);
    return MP_OBJ_FROM_PTR(t);
}
static MP_DEFINE_CONST_FUN_OBJ_2(vfs_posix_statvfs_obj, vfs_posix_statvfs);

#endif

static const mp_rom_map_elem_t vfs_posix_locals_dict_table[] = {
    { MP_ROM_QSTR(MP_QSTR_mount), MP_ROM_PTR(&vfs_posix_mount_obj) },
    { MP_ROM_QSTR(MP_QSTR_umount), MP_ROM_PTR(&vfs_posix_umount_obj) },
    { MP_ROM_QSTR(MP_QSTR_open), MP_ROM_PTR(&vfs_posix_open_obj) },

    { MP_ROM_QSTR(MP_QSTR_chdir), MP_ROM_PTR(&vfs_posix_chdir_obj) },
    { MP_ROM_QSTR(MP_QSTR_getcwd), MP_ROM_PTR(&vfs_posix_getcwd_obj) },
    { MP_ROM_QSTR(MP_QSTR_ilistdir), MP_ROM_PTR(&vfs_posix_ilistdir_obj) },
    { MP_ROM_QSTR(MP_QSTR_mkdir), MP_ROM_PTR(&vfs_posix_mkdir_obj) },
    { MP_ROM_QSTR(MP_QSTR_remove), MP_ROM_PTR(&vfs_posix_remove_obj) },
    { MP_ROM_QSTR(MP_QSTR_rename), MP_ROM_PTR(&vfs_posix_rename_obj) },
    { MP_ROM_QSTR(MP_QSTR_rmdir), MP_ROM_PTR(&vfs_posix_rmdir_obj) },
    { MP_ROM_QSTR(MP_QSTR_stat), MP_ROM_PTR(&vfs_posix_stat_obj) },
    #if MICROPY_PY_OS_STATVFS
    { MP_ROM_QSTR(MP_QSTR_statvfs), MP_ROM_PTR(&vfs_posix_statvfs_obj) },
    #endif
};
static MP_DEFINE_CONST_DICT(vfs_posix_locals_dict, vfs_posix_locals_dict_table);

static const mp_vfs_proto_t vfs_posix_proto = {
    .import_stat = mp_vfs_posix_import_stat,
};

MP_DEFINE_CONST_OBJ_TYPE(
    mp_type_vfs_posix,
    MP_QSTR_VfsPosix,
    MP_TYPE_FLAG_NONE,
    make_new, vfs_posix_make_new,
    protocol, &vfs_posix_proto,
    locals_dict, &vfs_posix_locals_dict
    );

#endif // MICROPY_VFS_POSIX
