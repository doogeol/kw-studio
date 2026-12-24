/* <ctype.h> for programs, compiled into the program. ASCII only, no locale, no table. c is the value of an unsigned char, or
 * EOF, which belongs to no class. Any context. */
#ifndef KW_POSIX_CTYPE_H
#define KW_POSIX_CTYPE_H

/* '0'..'9' */
static inline int isdigit(int c)
{
    return (unsigned)c - '0' < 10u;
}

/* 'A'..'Z' */
static inline int isupper(int c)
{
    return (unsigned)c - 'A' < 26u;
}

/* 'a'..'z' */
static inline int islower(int c)
{
    return (unsigned)c - 'a' < 26u;
}

/* A letter */
static inline int isalpha(int c)
{
    return ((unsigned)c | 32u) - 'a' < 26u;
}

/* A letter or a digit */
static inline int isalnum(int c)
{
    return isalpha(c) || isdigit(c);
}

/* A hexadecimal digit, small or capital */
static inline int isxdigit(int c)
{
    return isdigit(c) || ((unsigned)c | 32u) - 'a' < 6u;
}

/* A blank, or one of \t \n \v \f \r */
static inline int isspace(int c)
{
    return c == ' ' || (unsigned)c - '\t' < 5u;
}

/* A character that takes a place on paper, the blank included */
static inline int isprint(int c)
{
    return (unsigned)c - ' ' < 95u;
}

/* The capital of a small letter; any other value as it is */
static inline int toupper(int c)
{
    return islower(c) ? c - 32 : c;
}

/* The small letter of a capital; any other value as it is */
static inline int tolower(int c)
{
    return isupper(c) ? c + 32 : c;
}

#endif /* KW_POSIX_CTYPE_H */
