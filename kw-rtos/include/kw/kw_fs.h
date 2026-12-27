/**
 * @file
 * \~english @brief kw-rtos file system: littlefs (third_party/littlefs) behind a small, thread-safe API with no dynamic
 *           allocation.
 *
 *           littlefs gives power-loss resilience (a file is either the old or the new version after a reset) and wear leveling on
 *           NOR/NAND flash.
 *
 *           littlefs and every file that includes this header must see the same littlefs options, because they change struct
 *           layouts. The options come from kw/kw_config.h, which the build forces into every translation unit, lfs.c included.
 * \~korean  @brief kw-rtos 파일 시스템은 littlefs(third_party/littlefs)를 동적 할당 없이 작은 스레드 안전 API로 제공한다.
 *           littlefs는 갑자기 전원이 끊겨도 리셋 후 각 파일이 이전 버전 또는 새 버전으로 남도록 하며 NOR/NAND 플래시의 마모를
 *           고르게 분산한다. littlefs 옵션에 따라 구조체 배치가 바뀌므로 littlefs와 이 헤더를 포함하는 모든 파일이 같은 옵션을
 *           봐야 한다. 빌드 시 lfs.c를 포함한 모든 번역 단위에 kw/kw_config.h를 강제로 포함해 이 옵션을 제공한다.
 */
#ifndef KW_FS_H
#define KW_FS_H

#include <kw/blockdev.h>               /* kw_blockdev_t, the RAM disk / kw_blockdev_t와 RAM 디스크 */
#include <kw/kw.h>

#if !KW_CFG_FS
#error "kw/kw_fs.h needs KW_CFG_FS=1"
#endif
#if !defined(LFS_NO_MALLOC) || !defined(LFS_NO_ASSERT) || !defined(LFS_NO_DEBUG) || !defined(LFS_NO_WARN) || \
    !defined(LFS_NO_ERROR) || !defined(LFS_NAME_MAX)
#error "the littlefs options come from kw/kw_config.h: include it (or kw/kw.h) before lfs.h"
#endif
#if LFS_NAME_MAX != KW_CFG_FS_NAME_MAX
#error "LFS_NAME_MAX is not KW_CFG_FS_NAME_MAX: it is set by kw/kw_config.h only"
#endif
#ifdef LFS_THREADSAFE
#error "LFS_THREADSAFE: kw_fs.c takes the mutex itself and gives littlefs no lock functions"
#endif
#include "lfs.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief Flags of kw_fs_open(): one of the first three, with any of the others.
 *           They are not the numbers of <fcntl.h>, where reading only is 0; here a call without an access mode is refused.
 * \~korean  @brief kw_fs_open()의 플래그다.
 *           처음 세 개 중 하나를 고르고 나머지는 자유롭게 조합한다. 읽기 전용이 0인 <fcntl.h>와 값이 다르다. 여기서는 접근 모드를
 *           지정하지 않은 호출을 거부한다.
 */
#define KW_FS_O_RDONLY LFS_O_RDONLY     /**<
     * \~english @brief read only
     * \~korean  @brief 읽기 전용
     */
#define KW_FS_O_WRONLY LFS_O_WRONLY     /**<
     * \~english @brief write only
     * \~korean  @brief 쓰기 전용
     */
#define KW_FS_O_RDWR   LFS_O_RDWR       /**<
     * \~english @brief read and write
     * \~korean  @brief 읽기와 쓰기
     */
#define KW_FS_O_CREAT  LFS_O_CREAT      /**<
     * \~english @brief create the file if it is missing
     * \~korean  @brief 파일이 없으면 만든다.
     */
#define KW_FS_O_EXCL   LFS_O_EXCL       /**<
     * \~english @brief KW_EEXIST if the file exists
     * \~korean  @brief 파일이 이미 있으면 KW_EEXIST다.
     */
#define KW_FS_O_TRUNC  LFS_O_TRUNC      /**<
     * \~english @brief empty the file
     * \~korean  @brief 파일 내용을 비운다.
     */
#define KW_FS_O_APPEND LFS_O_APPEND     /**<
     * \~english @brief every write goes to the end
     * \~korean  @brief 항상 파일 끝에 쓴다.
     */

/**
 * \~english @brief What the offset of kw_fs_seek() is counted from: the start of the file, the position, the end of the file.
 * \~korean  @brief kw_fs_seek() 오프셋의 기준점이다.
 *           순서대로 파일 시작, 현재 위치, 파일 끝이다.
 */
#define KW_FS_SEEK_SET LFS_SEEK_SET
#define KW_FS_SEEK_CUR LFS_SEEK_CUR
#define KW_FS_SEEK_END LFS_SEEK_END

/**
 * \~english @brief One file system, supplied by the caller.
 *           The fields are private.
 * \~korean  @brief 호출자가 제공하는 파일 시스템 하나다.
 *           필드는 내부용이다.
 */
typedef struct kw_fs {
    lfs_t lfs;
    struct lfs_config cfg;
    const kw_blockdev_t *dev;
    struct kw_fs *next;         /**<
         * \~english @brief list of the mounted file systems
         * \~korean  @brief 마운트된 파일 시스템 목록
         */
    struct kw_file *files;      /**<
         * \~english @brief what is open, linked by `next` of the objects
         * \~korean  @brief 열려 있는 객체를 각 객체의 `next`로 연결한 목록
         */
    struct kw_dir *dirs;
    kw_mutex_t lock;
    uint32_t bad_requests;      /**<
         * \~english @brief see kw_fs_bad_requests()
         * \~korean  @brief kw_fs_bad_requests()를 참고한다.
         */
    uint8_t mounted;
    uint8_t read_buf[KW_CFG_FS_CACHE];
    uint8_t prog_buf[KW_CFG_FS_CACHE];
    uint8_t lookahead[KW_CFG_FS_LOOKAHEAD];
} kw_fs_t;

/**
 * \~english @brief One file, supplied by the caller.
 *           It must stay where it is, and valid, until kw_fs_close(). A zeroed object is a file that is not open. The fields are
 *           private.
 * \~korean  @brief 호출자가 제공하는 파일 하나다.
 *           kw_fs_close()까지 같은 위치에서 유효해야 한다. 0으로 초기화한 객체는 열리지 않은 파일이다. 필드는 내부용이다.
 */
typedef struct kw_file {
    lfs_file_t f;
    struct lfs_file_config cfg;
    kw_fs_t *fs;                /**<
         * \~english @brief set by kw_fs_open() and kept: names the mutex for `open`
         * \~korean  @brief kw_fs_open()이 설정한 뒤 유지한다.
         *           `open`에 쓸 mutex를 지정한다.
         */
    struct kw_file *next;
    uint8_t open;
    uint8_t buf[KW_CFG_FS_CACHE];
} kw_file_t;

/**
 * \~english @brief One directory that is being read, supplied by the caller, with the same rules until kw_fs_closedir().
 *           The fields are private.
 * \~korean  @brief 호출자가 제공하는 읽기 중인 디렉터리 하나다.
 *           kw_fs_closedir()까지 파일과 같은 규칙을 따른다. 필드는 내부용이다.
 */
typedef struct kw_dir {
    lfs_dir_t d;
    kw_fs_t *fs;
    struct kw_dir *next;
    uint8_t open;
} kw_dir_t;

/**
 * \~english @brief What kw_fs_readdir() and kw_fs_stat() report.
 * \~korean  @brief kw_fs_readdir()와 kw_fs_stat()이 알려 주는 정보다.
 */
typedef struct kw_fs_dirent {
    char name[LFS_NAME_MAX + 1];    /**<
         * \~english @brief without the path, with a terminating 0
         * \~korean  @brief 경로를 뺀 이름으로 끝에 0을 붙인다.
         */
    uint32_t size;                  /**<
         * \~english @brief bytes; 0 for a directory
         * \~korean  @brief 바이트 수다.
         *           디렉터리는 0이다.
         */
    uint8_t is_dir;                 /**<
         * \~english @brief 1: a directory, 0: a file
         * \~korean  @brief 디렉터리는 1, 파일은 0이다.
         */
} kw_fs_dirent_t;

/* ---- rules for every kw_fs_ function that does not say otherwise --------
 * Thread context only: it takes the mutex of the file system, once per call, and waits for the device.
 *
 * Several threads may use one file system and also one file or directory: their calls take place one after the other,
 * and they share the position. A call that meets the kw_fs_close() of another thread either happens before it, whole,
 * or answers KW_EINVAL.
 *
 * Results: KW_OK, or a negative one:
 *   KW_EINVAL   a bad argument, a path that leads through a file, a name that is too long; the file system is not
 *               mounted; the file or directory is not open (never opened, closed already, ended by an unmount)
 *   KW_ENOENT   the file, or a directory of the path, does not exist
 *   KW_ENOSPC   the device is full
 *   KW_EIO      the device reports an error, or its contents are damaged
 *   KW_EISR     called in an interrupt handler
 * Paths are separated by '/' and start at the top directory, with or without a leading '/'.
 * 별도 설명이 없는 모든 kw_fs_ 함수에 적용되는 규칙이다. 스레드 문맥에서만 호출한다. 호출마다 파일 시스템의 mutex를 한 번 잡고
 * 장치를 기다린다. 여러 스레드가 같은 파일 시스템이나 같은 파일 또는 디렉터리를 써도 된다. 호출은 하나씩 순서대로 처리하며
 * 현재 위치를 공유한다. 다른 스레드의 kw_fs_close()와 겹친 호출은 닫기 전에 전부 끝나거나 KW_EINVAL을 반환한다. 성공하면
 * KW_OK, 오류면 음수를 반환한다. 잘못된 인자, 파일을 중간에 거치는 경로, 너무 긴 이름, 마운트되지 않은 파일 시스템, 열려 있지
 * 않은 파일이나 디렉터리(한 번도 열지 않았거나 이미 닫았거나 마운트 해제 시 종료됨)는 KW_EINVAL이다. 파일이나 경로 중
 * 디렉터리가 없으면 KW_ENOENT, 장치가 가득 차면 KW_ENOSPC, 장치가 오류를 보고하거나 내용이 손상됐으면 KW_EIO, 인터럽트
 * 핸들러에서 호출하면 KW_EISR이다. 경로는 '/'로 구분하며 맨 앞에 '/'가 있든 없든 최상위 디렉터리에서 시작한다. */

/**
 * \~english @brief Mount the file system on `dev`.
 *             fs                 work space of the caller; its old contents do not matter. No other thread may use it meanwhile.
 *             dev                the storage; it and `fs` must stay valid until kw_fs_unmount()
 *           format_if_needed   non-zero: a device that cannot be mounted is formatted, which ERASES it, and mounted If `fs` is
 *                              mounted already, that mount ends as if the power had failed: nothing is written, and what was open
 *                              on it is not open any more. KW_EINVAL also for a device whose geometry does not fit
 *                              KW_CFG_FS_CACHE, or that has 2^32 pieces of read_size bytes or more. KW_EIO: without
 *                              format_if_needed, also for a file system that was made for a device of another size.
 * \~korean  @brief `dev`의 파일 시스템을 마운트한다.
 *           fs는 호출자의 작업 공간이며 기존 내용은 상관없다. 작업 중 다른 스레드가 쓰면 안 된다. dev는 저장 장치로 `fs`와 함께
 *           kw_fs_unmount()까지 유효해야 한다. format_if_needed가 0이 아니면 마운트할 수 없는 장치를 포맷해 내용을 지우고
 *           마운트한다. `fs`가 이미 마운트돼 있다면 전원이 끊긴 것처럼 기존 마운트를 끝낸다. 아무것도 쓰지 않으며 열려 있던
 *           객체는 모두 닫힌다. 장치 구성이 KW_CFG_FS_CACHE에 맞지 않거나 장치에 read_size바이트 조각이 2^32개 이상이면 이 경우도
 *           KW_EINVAL이다. format_if_needed가 꺼져 있으면 크기가 다른 장치용으로 만든 파일 시스템도 KW_EIO다.
 */
int kw_fs_mount(kw_fs_t *fs, const kw_blockdev_t *dev, int format_if_needed);

/**
 * \~english @brief End the use of the device.
 *           Waits for a call that is in progress. Close all files first: one that is still open loses what it has not committed,
 *           and further calls on it answer KW_EINVAL. `fs` may be reused when no other thread is in or before a call on it; if it
 *           is the root file system, kw_fs_set_root() names another one, or NULL, before that.
 * \~korean  @brief 장치 사용을 끝낸다.
 *           진행 중인 호출이 끝날 때까지 기다린다. 파일을 먼저 모두 닫아야 한다. 열려 있던 파일은 커밋하지 않은 내용을 잃고 이후
 *           호출은 KW_EINVAL을 반환한다. 다른 스레드가 `fs`를 대상으로 한 호출을 진행 중이거나 시작하려는 상태가 아닐 때 `fs`를
 *           재사용할 수 있다. 루트 파일 시스템이라면 그 전에 kw_fs_set_root()로 다른 파일 시스템이나 NULL을 지정한다.
 */
int kw_fs_unmount(kw_fs_t *fs);

/**
 * \~english @brief Write an empty file system: ERASES the device.
 *           `fs` is work space and must not be mounted; mount it afterwards.
 * \~korean  @brief 빈 파일 시스템을 써서 장치 내용을 지운다.
 *           `fs`는 작업 공간이며 마운트된 상태여서는 안 된다. 작업 후 마운트한다.
 */
int kw_fs_format(kw_fs_t *fs, const kw_blockdev_t *dev);

/**
 * \~english @brief Name the root file system, the one that loadable modules use.
 *           Called by the code that mounts it, after kw_fs_mount(); NULL: there is none, as at the start. It takes no lock and
 *           does not look at `fs`. Any context.
 * \~korean  @brief 동적 로드 모듈이 쓸 루트 파일 시스템을 지정한다.
 *           마운트하는 코드에서 kw_fs_mount() 뒤에 호출한다. NULL이면 처음처럼 루트가 없다. 잠금을 잡지 않고 `fs` 내용도 보지
 *           않는다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
void kw_fs_set_root(kw_fs_t *fs);

/**
 * \~english @brief The file system named by kw_fs_set_root(), or NULL.
 *           Calls on one that is not mounted answer KW_EINVAL. Any context.
 * \~korean  @brief kw_fs_set_root()로 지정한 파일 시스템 또는 NULL이다.
 *           마운트되지 않은 파일 시스템에 대한 호출은 KW_EINVAL을 반환한다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
kw_fs_t *kw_fs_root(void);

/**
 * \~english @brief Open the file `path`.
 *           `flags`: KW_FS_O_RDONLY, KW_FS_O_WRONLY or KW_FS_O_RDWR, with any of the other KW_FS_O_ flags. After an error there
 *           is nothing to close. KW_EINVAL also for a directory and for flags without an access mode; KW_EEXIST: see
 *           KW_FS_O_EXCL; KW_EBUSY: `file` is open on this file system already. One that is open on another file system has to be
 *           closed first: that is not checked.
 * \~korean  @brief 파일 `path`를 연다.
 *           `flags`에는 KW_FS_O_RDONLY, KW_FS_O_WRONLY, KW_FS_O_RDWR 중 하나를 지정하고 다른 KW_FS_O_ 플래그를 조합할 수 있다.
 *           오류가 나면 닫을 필요가 없다. 디렉터리이거나 접근 모드가 없는 플래그도 KW_EINVAL이다. KW_EEXIST는 KW_FS_O_EXCL을
 *           참고한다. `file`이 이 파일 시스템에서 이미 열려 있으면 KW_EBUSY다. 다른 파일 시스템에서 열려 있다면 먼저 닫아야 하며
 *           이 조건은 검사하지 않는다.
 */
int kw_fs_open(kw_fs_t *fs, kw_file_t *file, const char *path, int flags);

/**
 * \~english @brief Write what is in the buffers, make data and size permanent, and end the use of `file`: what was written before
 *           this call or kw_fs_sync() is not on the device until then.
 *           The file is closed also when the result is an error.
 * \~korean  @brief 버퍼 내용을 쓰고 데이터와 크기를 영구 반영한 뒤 `file` 사용을 끝낸다.
 *           그동안 쓴 내용은 이 함수나 kw_fs_sync()를 호출해야 장치에 반영된다. 오류를 반환해도 파일은 닫힌다.
 */
int kw_fs_close(kw_file_t *file);

/**
 * \~english @brief The same commit, and the file stays open.
 * \~korean  @brief 같은 방식으로 커밋하고 파일은 열어 둔다.
 */
int kw_fs_sync(kw_file_t *file);

/**
 * \~english @brief Transfer `size` bytes at the position and move it on.
 *           Return the number of bytes, which for kw_fs_read() is less than `size` at the end of the file and 0 behind it, or a
 *           negative result; KW_EPERM: the file was opened for the other direction only; KW_EINVAL: more bytes to write than a
 *           file can have, 2^31 - 1; or a buffer to read into that is NULL or meets the running firmware (kw_guard_dest(),
 *           kw/guard.h), whether the bytes would come from the device or from a cache.
 * \~korean  @brief 현재 위치에서 `size`바이트를 전송하고 위치를 앞으로 옮긴다.
 *           전송한 바이트 수 또는 음수 오류를 반환한다. kw_fs_read()는 파일 끝에 도달하면 `size`보다 작고 끝을 지나면 0이다. 반대
 *           방향으로만 파일을 열었으면 KW_EPERM이다. 쓰려는 바이트 수가 파일 한도인 2^31 - 1을 넘거나 읽기 대상 버퍼가 NULL이거나
 *           실행 중인 펌웨어와 겹치면 KW_EINVAL이다(kw/guard.h의 kw_guard_dest()). 장치에서 읽든 캐시에서 읽든 같다.
 */
int kw_fs_read(kw_file_t *file, void *buf, uint32_t size);
int kw_fs_write(kw_file_t *file, const void *buf, uint32_t size);

/**
 * \~english @brief Move the position to `off` bytes from `whence` (KW_FS_SEEK_SET, KW_FS_SEEK_CUR or KW_FS_SEEK_END).
 *           Returns the new position in bytes from the start, or a negative result; KW_EINVAL for one before the start.
 * \~korean  @brief `whence`(KW_FS_SEEK_SET, KW_FS_SEEK_CUR, KW_FS_SEEK_END)를 기준으로 `off`바이트 떨어진 위치로 옮긴다.
 *           파일 시작부터 새 위치까지 바이트 수 또는 음수 오류를 반환한다. 시작보다 앞이면 KW_EINVAL이다.
 */
int kw_fs_seek(kw_file_t *file, int32_t off, int whence);

/**
 * \~english @brief Returns the size of the file in bytes, with what has been written and not committed, or a negative result.
 * \~korean  @brief 아직 커밋하지 않은 쓰기까지 포함한 파일 크기를 바이트로 반환한다.
 *           오류면 음수다.
 */
int kw_fs_size(kw_file_t *file);

/**
 * \~english @brief Remove a file or an empty directory; KW_EBUSY if the directory is not empty.
 * \~korean  @brief 파일이나 빈 디렉터리를 삭제한다.
 *           디렉터리가 비어 있지 않으면 KW_EBUSY다.
 */
int kw_fs_remove(kw_fs_t *fs, const char *path);

/**
 * \~english @brief Rename or move; a file `to` is replaced in one step, so that at any time one of the two is there.
 * \~korean  @brief 이름을 바꾸거나 이동한다.
 *           파일 `to`는 한 번에 교체하므로 어느 시점에나 두 파일 중 하나는 존재한다.
 */
int kw_fs_rename(kw_fs_t *fs, const char *from, const char *to);

/**
 * \~english @brief Make a directory; its parent must exist.
 *           KW_EEXIST if the name is taken.
 * \~korean  @brief 디렉터리를 만든다.
 *           부모 디렉터리가 있어야 한다. 이름이 이미 쓰이고 있으면 KW_EEXIST다.
 */
int kw_fs_mkdir(kw_fs_t *fs, const char *path);

/**
 * \~english @brief Name, size and kind of `path`; `out` may be NULL to ask only whether it exists.
 *           The size is the committed one.
 * \~korean  @brief `path`의 이름, 크기, 종류를 알려 준다.
 *           존재 여부만 확인하려면 `out`을 NULL로 지정해도 된다. 크기는 커밋된 값이다.
 */
int kw_fs_stat(kw_fs_t *fs, const char *path, kw_fs_dirent_t *out);

/**
 * \~english @brief Open the directory `path` for kw_fs_readdir().
 *           After an error there is nothing to close. KW_EINVAL also for a file; KW_EBUSY: `dir` is open on this file system
 *           already.
 * \~korean  @brief kw_fs_readdir()로 읽을 디렉터리 `path`를 연다.
 *           오류가 나면 닫을 필요가 없다. 파일인 경우도 KW_EINVAL이다. `dir`이 이 파일 시스템에서 이미 열려 있으면 KW_EBUSY다.
 */
int kw_fs_opendir(kw_fs_t *fs, kw_dir_t *dir, const char *path);

/**
 * \~english @brief The next entry, without "." and "..".
 *           1: `out` holds an entry, 0: end of the directory, negative: an error.
 * \~korean  @brief "."과 ".."를 제외한 다음 항목을 읽는다.
 *           1이면 `out`에 항목이 있고, 0이면 디렉터리 끝이며 음수면 오류다.
 */
int kw_fs_readdir(kw_dir_t *dir, kw_fs_dirent_t *out);

/**
 * \~english @brief Ends the use of `dir`.
 * \~korean  @brief `dir` 사용을 끝낸다.
 */
int kw_fs_closedir(kw_dir_t *dir);

/**
 * \~english @brief Blocks in use and in total (the size of a block is that of the device).
 *           Either pointer may be NULL. Looks at the whole file system: the time grows with its contents.
 * \~korean  @brief 사용 중인 블록 수와 전체 블록 수를 알려 준다.
 *           블록 크기는 장치와 같다. 어느 포인터든 NULL로 지정할 수 있다. 파일 시스템 전체를 확인하므로 내용이 많을수록 오래
 *           걸린다.
 */
int kw_fs_usage(kw_fs_t *fs, uint32_t *used_blocks, uint32_t *total_blocks);

/**
 * \~english @brief How often littlefs has asked for a block or a piece that the device does not have, since the mount; 0 if `fs`
 *           is not mounted.
 *           Such a request never reaches the driver. Anything but 0 means that the file system on the medium, or the memory of
 *           this one, is damaged: save what can still be read and format it.
 * \~korean  @brief 마운트 후 littlefs가 장치에 없는 블록이나 조각을 요청한 횟수다.
 *           `fs`가 마운트되지 않았으면 0이다. 그런 요청은 드라이버에 전달되지 않는다. 0이 아니면 매체의 파일 시스템이나 메모리의
 *           파일 시스템이 손상된 것이다. 아직 읽을 수 있는 데이터를 보관하고 포맷한다.
 */
uint32_t kw_fs_bad_requests(kw_fs_t *fs);

/**
 * \~english @brief Close every file and directory, on every mounted file system, whose object starts at an address in lo to hi -
 *           1, as kw_fs_close() and kw_fs_closedir() do: what was written is committed.
 *           For the unload of a module, before its memory is freed: the file system would follow its lists into that memory. No
 *           thread may be using the objects any more. Files whose close reported an error are closed and counted as well. Returns
 *           the number of objects closed; 0 in an interrupt handler, which has closed nothing.
 * \~korean  @brief 마운트된 모든 파일 시스템에서 객체의 시작 주소가 lo부터 hi - 1 사이인 파일과 디렉터리를 모두 닫는다.
 *           kw_fs_close() 및 kw_fs_closedir()처럼 쓴 내용을 커밋한다. 모듈 언로드 시 파일 시스템이 목록을 따라 모듈 메모리에
 *           접근할 수 있으므로 그 메모리를 해제하기 전에 호출한다. 어떤 스레드도 해당 객체를 사용 중이어서는 안 된다. 닫기 오류가
 *           난 파일도 닫고 개수에 포함한다. 닫은 객체 수를 반환한다. 인터럽트 핸들러에서는 아무것도 닫지 않고 0을 반환한다.
 */
uint32_t kw_fs_purge(uintptr_t lo, uintptr_t hi);

/* ---- convenience -------------------------------------------------------
 * 편의 함수 */
/**
 * \~english @brief Read a whole small file: at most `max` bytes.
 *           Returns their number or a negative result. The file object is on the caller's stack: KW_CFG_FS_CACHE bytes and more,
 *           for both functions.
 * \~korean  @brief 작은 파일 전체에서 최대 `max`바이트를 읽는다.
 *           읽은 바이트 수 또는 음수 오류를 반환한다. 두 함수 모두 호출자 스택에 파일 객체를 두므로 KW_CFG_FS_CACHE바이트 이상을
 *           쓴다.
 */
int kw_fs_read_file(kw_fs_t *fs, const char *path, void *buf, uint32_t max);

/**
 * \~english @brief Create or replace a whole small file with `size` bytes.
 *           After a power cut it holds either the old or the new content.
 * \~korean  @brief `size`바이트로 작은 파일 전체를 만들거나 교체한다.
 *           전원이 끊겨도 이전 내용과 새 내용 중 하나는 남는다.
 */
int kw_fs_write_file(kw_fs_t *fs, const char *path, const void *buf, uint32_t size);

/* ---- shell commands (needs subsys/shell/kw_shell.c) --------------------
 * 셸 명령(subsys/shell/kw_shell.c 필요) */
/**
 * \~english @brief Adds ls, cat, rm, mv, mkdir, df and put to the shell.
 *           They work on `fs`; a second call names another file system. KW_OK, or KW_EINVAL for NULL. Thread context, or before
 *           the scheduler starts.
 * \~korean  @brief 셸에 ls, cat, rm, mv, mkdir, df, put 명령을 추가한다.
 *           명령은 `fs`에서 동작하며 다시 호출하면 다른 파일 시스템을 지정한다. 성공하면 KW_OK, NULL이면 KW_EINVAL이다. 스레드
 *           문맥이나 스케줄러 시작 전에 호출한다.
 */
int kw_fs_shell_init(kw_fs_t *fs);

#ifdef __cplusplus
}
#endif
#endif /* KW_FS_H / KW_FS_H 헤더 가드 끝. */
