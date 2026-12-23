#include "benchmark_file.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
#ifdef _WIN32
# include <io.h>
# include <share.h>
# include <windows.h>
#else
# include <unistd.h>
#endif

#include "util/str.h"

FILE *
sc_benchmark_file_open(const char *filename) {
#ifdef _WIN32
    wchar_t *path = sc_str_to_wchars(filename);
    if (!path) {
        errno = EINVAL;
        return NULL;
    }
    int fd = _wsopen(path, _O_CREAT | _O_EXCL | _O_WRONLY | _O_BINARY
                     | _O_NOINHERIT, _SH_DENYWR, _S_IREAD | _S_IWRITE);
    int error = errno;
    free(path);
    if (fd < 0) {
        errno = error;
        return NULL;
    }
    FILE *file = _fdopen(fd, "wb");
    if (!file) {
        error = errno;
        _close(fd);
        errno = error;
    }
#else
    int fd = open(filename, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC,
                  S_IRUSR | S_IWUSR);
    if (fd < 0) {
        return NULL;
    }
    FILE *file = fdopen(fd, "wb");
    if (!file) {
        int error = errno;
        close(fd);
        errno = error;
    }
#endif
    return file;
}

bool
sc_benchmark_file_conflicts(FILE *file, const char *filename) {
    if (!file || !filename) {
        return false;
    }
#ifdef _WIN32
    wchar_t *path = sc_str_to_wchars(filename);
    if (!path) {
        return true;
    }
    HANDLE other = CreateFileW(path, 0,
                               FILE_SHARE_READ | FILE_SHARE_WRITE
                               | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS, NULL);
    DWORD error = GetLastError();
    free(path);
    if (other == INVALID_HANDLE_VALUE) {
        return error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND;
    }
    HANDLE output = (HANDLE) _get_osfhandle(_fileno(file));
    BY_HANDLE_FILE_INFORMATION a;
    BY_HANDLE_FILE_INFORMATION b;
    bool conflict = !GetFileInformationByHandle(output, &a)
                 || !GetFileInformationByHandle(other, &b)
                 || (a.dwVolumeSerialNumber == b.dwVolumeSerialNumber
                  && a.nFileIndexHigh == b.nFileIndexHigh
                  && a.nFileIndexLow == b.nFileIndexLow);
    CloseHandle(other);
    return conflict;
#else
    struct stat a;
    struct stat b;
    if (stat(filename, &b)) {
        return errno != ENOENT && errno != ENOTDIR;
    }
    return fstat(fileno(file), &a)
        || (a.st_dev == b.st_dev && a.st_ino == b.st_ino);
#endif
}
