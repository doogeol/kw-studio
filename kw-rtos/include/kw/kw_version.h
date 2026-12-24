/* The version of kw-rtos, in one place. Tools read the numbers with a regular expression (scripts/kw version, scripts/kw
 * release), C and assembly include the file, and the identity block of an image (KW_CFG_IMAGE_INFO) carries them. It is the
 * version of this source tree; that of a product firmware is KW_CFG_BOOT_VERSION. Preprocessor lines only. */
#ifndef KW_VERSION_H
#define KW_VERSION_H

/* Changes that break programs written for the version before; 0: every version may. 0..255. */
#define KW_VERSION_MAJOR 0
/* New functions, old programs keep working. 0..255. */
#define KW_VERSION_MINOR 1
/* Corrections only. 0..255. */
#define KW_VERSION_PATCH 0
/* What follows the numbers: "-dev" between two releases, "" in a release. A string literal. */
#define KW_VERSION_EXTRA "-dev"

/* The three numbers as one that grows with every version: major << 16 | minor << 8 | patch. For #if as well:
 * #if KW_VERSION_NUMBER >= 0x000200. KW_VERSION_EXTRA is not in it. */
#define KW_VERSION_NUMBER ((KW_VERSION_MAJOR << 16) | (KW_VERSION_MINOR << 8) | KW_VERSION_PATCH)

/* The value of a macro as a string literal (two steps, so that the argument is expanded first). */
#define KW_VERSION_STR_(x) #x
#define KW_VERSION_STR(x)  KW_VERSION_STR_(x)

/* The version for people, a string literal such as "0.1.0-dev". */
#define KW_VERSION_STRING  KW_VERSION_STR(KW_VERSION_MAJOR) "." KW_VERSION_STR(KW_VERSION_MINOR) "." \
                           KW_VERSION_STR(KW_VERSION_PATCH) KW_VERSION_EXTRA

#endif /* KW_VERSION_H */
