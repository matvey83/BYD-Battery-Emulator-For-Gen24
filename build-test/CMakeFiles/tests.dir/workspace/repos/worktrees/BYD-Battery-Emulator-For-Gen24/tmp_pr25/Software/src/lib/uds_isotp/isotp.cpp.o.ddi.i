# 0 "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/Software/src/lib/uds_isotp/isotp.cpp"
# 1 "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/build-test//"
# 0 "<built-in>"
# 0 "<command-line>"
# 1 "/usr/include/stdc-predef.h" 1 3 4
# 0 "<command-line>" 2
# 1 "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/Software/src/lib/uds_isotp/isotp.cpp"
# 1 "/usr/include/string.h" 1 3 4
# 26 "/usr/include/string.h" 3 4
# 1 "/usr/include/x86_64-linux-gnu/bits/libc-header-start.h" 1 3 4
# 33 "/usr/include/x86_64-linux-gnu/bits/libc-header-start.h" 3 4
# 1 "/usr/include/features.h" 1 3 4
# 415 "/usr/include/features.h" 3 4
# 1 "/usr/include/features-time64.h" 1 3 4
# 20 "/usr/include/features-time64.h" 3 4
# 1 "/usr/include/x86_64-linux-gnu/bits/wordsize.h" 1 3 4
# 21 "/usr/include/features-time64.h" 2 3 4
# 1 "/usr/include/x86_64-linux-gnu/bits/timesize.h" 1 3 4
# 19 "/usr/include/x86_64-linux-gnu/bits/timesize.h" 3 4
# 1 "/usr/include/x86_64-linux-gnu/bits/wordsize.h" 1 3 4
# 20 "/usr/include/x86_64-linux-gnu/bits/timesize.h" 2 3 4
# 22 "/usr/include/features-time64.h" 2 3 4
# 416 "/usr/include/features.h" 2 3 4
# 523 "/usr/include/features.h" 3 4
# 1 "/usr/include/x86_64-linux-gnu/sys/cdefs.h" 1 3 4
# 730 "/usr/include/x86_64-linux-gnu/sys/cdefs.h" 3 4
# 1 "/usr/include/x86_64-linux-gnu/bits/wordsize.h" 1 3 4
# 731 "/usr/include/x86_64-linux-gnu/sys/cdefs.h" 2 3 4
# 1 "/usr/include/x86_64-linux-gnu/bits/long-double.h" 1 3 4
# 732 "/usr/include/x86_64-linux-gnu/sys/cdefs.h" 2 3 4
# 524 "/usr/include/features.h" 2 3 4
# 547 "/usr/include/features.h" 3 4
# 1 "/usr/include/x86_64-linux-gnu/gnu/stubs.h" 1 3 4
# 10 "/usr/include/x86_64-linux-gnu/gnu/stubs.h" 3 4
# 1 "/usr/include/x86_64-linux-gnu/gnu/stubs-64.h" 1 3 4
# 11 "/usr/include/x86_64-linux-gnu/gnu/stubs.h" 2 3 4
# 548 "/usr/include/features.h" 2 3 4
# 34 "/usr/include/x86_64-linux-gnu/bits/libc-header-start.h" 2 3 4
# 27 "/usr/include/string.h" 2 3 4


# 28 "/usr/include/string.h" 3 4
extern "C" {




# 1 "/usr/lib/gcc/x86_64-linux-gnu/14/include/stddef.h" 1 3 4
# 214 "/usr/lib/gcc/x86_64-linux-gnu/14/include/stddef.h" 3 4
typedef long unsigned int size_t;
# 34 "/usr/include/string.h" 2 3 4
# 43 "/usr/include/string.h" 3 4
extern void *memcpy (void *__restrict __dest, const void *__restrict __src,
       size_t __n) noexcept (true) __attribute__ ((__nonnull__ (1, 2)));


extern void *memmove (void *__dest, const void *__src, size_t __n)
     noexcept (true) __attribute__ ((__nonnull__ (1, 2)));





extern void *memccpy (void *__restrict __dest, const void *__restrict __src,
        int __c, size_t __n)
    noexcept (true) __attribute__ ((__nonnull__ (1, 2))) __attribute__ ((__access__ (__write_only__, 1, 4)));




extern void *memset (void *__s, int __c, size_t __n) noexcept (true) __attribute__ ((__nonnull__ (1)));


extern int memcmp (const void *__s1, const void *__s2, size_t __n)
     noexcept (true) __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2)));
# 80 "/usr/include/string.h" 3 4
extern int __memcmpeq (const void *__s1, const void *__s2, size_t __n)
     noexcept (true) __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2)));



extern "C++"
{
extern void *memchr (void *__s, int __c, size_t __n)
      noexcept (true) __asm ("memchr") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1)));
extern const void *memchr (const void *__s, int __c, size_t __n)
      noexcept (true) __asm ("memchr") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1)));
# 105 "/usr/include/string.h" 3 4
}
# 115 "/usr/include/string.h" 3 4
extern "C++" void *rawmemchr (void *__s, int __c)
     noexcept (true) __asm ("rawmemchr") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1)));
extern "C++" const void *rawmemchr (const void *__s, int __c)
     noexcept (true) __asm ("rawmemchr") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1)));







extern "C++" void *memrchr (void *__s, int __c, size_t __n)
      noexcept (true) __asm ("memrchr") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1)))
      __attribute__ ((__access__ (__read_only__, 1, 3)));
extern "C++" const void *memrchr (const void *__s, int __c, size_t __n)
      noexcept (true) __asm ("memrchr") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1)))
      __attribute__ ((__access__ (__read_only__, 1, 3)));
# 141 "/usr/include/string.h" 3 4
extern char *strcpy (char *__restrict __dest, const char *__restrict __src)
     noexcept (true) __attribute__ ((__nonnull__ (1, 2)));

extern char *strncpy (char *__restrict __dest,
        const char *__restrict __src, size_t __n)
     noexcept (true) __attribute__ ((__nonnull__ (1, 2)));


extern char *strcat (char *__restrict __dest, const char *__restrict __src)
     noexcept (true) __attribute__ ((__nonnull__ (1, 2)));

extern char *strncat (char *__restrict __dest, const char *__restrict __src,
        size_t __n) noexcept (true) __attribute__ ((__nonnull__ (1, 2)));


extern int strcmp (const char *__s1, const char *__s2)
     noexcept (true) __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2)));

extern int strncmp (const char *__s1, const char *__s2, size_t __n)
     noexcept (true) __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2)));


extern int strcoll (const char *__s1, const char *__s2)
     noexcept (true) __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2)));

extern size_t strxfrm (char *__restrict __dest,
         const char *__restrict __src, size_t __n)
    noexcept (true) __attribute__ ((__nonnull__ (2))) __attribute__ ((__access__ (__write_only__, 1, 3)));



# 1 "/usr/include/x86_64-linux-gnu/bits/types/locale_t.h" 1 3 4
# 22 "/usr/include/x86_64-linux-gnu/bits/types/locale_t.h" 3 4
# 1 "/usr/include/x86_64-linux-gnu/bits/types/__locale_t.h" 1 3 4
# 27 "/usr/include/x86_64-linux-gnu/bits/types/__locale_t.h" 3 4
struct __locale_struct
{

  struct __locale_data *__locales[13];


  const unsigned short int *__ctype_b;
  const int *__ctype_tolower;
  const int *__ctype_toupper;


  const char *__names[13];
};

typedef struct __locale_struct *__locale_t;
# 23 "/usr/include/x86_64-linux-gnu/bits/types/locale_t.h" 2 3 4

typedef __locale_t locale_t;
# 173 "/usr/include/string.h" 2 3 4


extern int strcoll_l (const char *__s1, const char *__s2, locale_t __l)
     noexcept (true) __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2, 3)));


extern size_t strxfrm_l (char *__dest, const char *__src, size_t __n,
    locale_t __l) noexcept (true) __attribute__ ((__nonnull__ (2, 4)))
     __attribute__ ((__access__ (__write_only__, 1, 3)));





extern char *strdup (const char *__s)
     noexcept (true) __attribute__ ((__malloc__)) __attribute__ ((__nonnull__ (1)));






extern char *strndup (const char *__string, size_t __n)
     noexcept (true) __attribute__ ((__malloc__)) __attribute__ ((__nonnull__ (1)));
# 224 "/usr/include/string.h" 3 4
extern "C++"
{
extern char *strchr (char *__s, int __c)
     noexcept (true) __asm ("strchr") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1)));
extern const char *strchr (const char *__s, int __c)
     noexcept (true) __asm ("strchr") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1)));
# 244 "/usr/include/string.h" 3 4
}






extern "C++"
{
extern char *strrchr (char *__s, int __c)
     noexcept (true) __asm ("strrchr") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1)));
extern const char *strrchr (const char *__s, int __c)
     noexcept (true) __asm ("strrchr") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1)));
# 271 "/usr/include/string.h" 3 4
}
# 281 "/usr/include/string.h" 3 4
extern "C++" char *strchrnul (char *__s, int __c)
     noexcept (true) __asm ("strchrnul") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1)));
extern "C++" const char *strchrnul (const char *__s, int __c)
     noexcept (true) __asm ("strchrnul") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1)));
# 293 "/usr/include/string.h" 3 4
extern size_t strcspn (const char *__s, const char *__reject)
     noexcept (true) __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2)));


extern size_t strspn (const char *__s, const char *__accept)
     noexcept (true) __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2)));


extern "C++"
{
extern char *strpbrk (char *__s, const char *__accept)
     noexcept (true) __asm ("strpbrk") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2)));
extern const char *strpbrk (const char *__s, const char *__accept)
     noexcept (true) __asm ("strpbrk") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2)));
# 321 "/usr/include/string.h" 3 4
}






extern "C++"
{
extern char *strstr (char *__haystack, const char *__needle)
     noexcept (true) __asm ("strstr") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2)));
extern const char *strstr (const char *__haystack, const char *__needle)
     noexcept (true) __asm ("strstr") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2)));
# 348 "/usr/include/string.h" 3 4
}







extern char *strtok (char *__restrict __s, const char *__restrict __delim)
     noexcept (true) __attribute__ ((__nonnull__ (2)));



extern char *__strtok_r (char *__restrict __s,
    const char *__restrict __delim,
    char **__restrict __save_ptr)
     noexcept (true) __attribute__ ((__nonnull__ (2, 3)));

extern char *strtok_r (char *__restrict __s, const char *__restrict __delim,
         char **__restrict __save_ptr)
     noexcept (true) __attribute__ ((__nonnull__ (2, 3)));





extern "C++" char *strcasestr (char *__haystack, const char *__needle)
     noexcept (true) __asm ("strcasestr") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2)));
extern "C++" const char *strcasestr (const char *__haystack,
         const char *__needle)
     noexcept (true) __asm ("strcasestr") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2)));
# 389 "/usr/include/string.h" 3 4
extern void *memmem (const void *__haystack, size_t __haystacklen,
       const void *__needle, size_t __needlelen)
     noexcept (true) __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 3)))
    __attribute__ ((__access__ (__read_only__, 1, 2)))
    __attribute__ ((__access__ (__read_only__, 3, 4)));



extern void *__mempcpy (void *__restrict __dest,
   const void *__restrict __src, size_t __n)
     noexcept (true) __attribute__ ((__nonnull__ (1, 2)));
extern void *mempcpy (void *__restrict __dest,
        const void *__restrict __src, size_t __n)
     noexcept (true) __attribute__ ((__nonnull__ (1, 2)));




extern size_t strlen (const char *__s)
     noexcept (true) __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1)));




extern size_t strnlen (const char *__string, size_t __maxlen)
     noexcept (true) __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1)));




extern char *strerror (int __errnum) noexcept (true);
# 444 "/usr/include/string.h" 3 4
extern char *strerror_r (int __errnum, char *__buf, size_t __buflen)
     noexcept (true) __attribute__ ((__nonnull__ (2))) __attribute__ ((__access__ (__write_only__, 2, 3)));




extern const char *strerrordesc_np (int __err) noexcept (true);

extern const char *strerrorname_np (int __err) noexcept (true);





extern char *strerror_l (int __errnum, locale_t __l) noexcept (true);



# 1 "/usr/include/strings.h" 1 3 4
# 23 "/usr/include/strings.h" 3 4
# 1 "/usr/lib/gcc/x86_64-linux-gnu/14/include/stddef.h" 1 3 4
# 24 "/usr/include/strings.h" 2 3 4






extern "C" {



extern int bcmp (const void *__s1, const void *__s2, size_t __n)
     noexcept (true) __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2)));


extern void bcopy (const void *__src, void *__dest, size_t __n)
  noexcept (true) __attribute__ ((__nonnull__ (1, 2)));


extern void bzero (void *__s, size_t __n) noexcept (true) __attribute__ ((__nonnull__ (1)));



extern "C++"
{
extern char *index (char *__s, int __c)
     noexcept (true) __asm ("index") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1)));
extern const char *index (const char *__s, int __c)
     noexcept (true) __asm ("index") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1)));
# 66 "/usr/include/strings.h" 3 4
}







extern "C++"
{
extern char *rindex (char *__s, int __c)
     noexcept (true) __asm ("rindex") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1)));
extern const char *rindex (const char *__s, int __c)
     noexcept (true) __asm ("rindex") __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1)));
# 94 "/usr/include/strings.h" 3 4
}
# 104 "/usr/include/strings.h" 3 4
extern int ffs (int __i) noexcept (true) __attribute__ ((__const__));





extern int ffsl (long int __l) noexcept (true) __attribute__ ((__const__));
__extension__ extern int ffsll (long long int __ll)
     noexcept (true) __attribute__ ((__const__));



extern int strcasecmp (const char *__s1, const char *__s2)
     noexcept (true) __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2)));


extern int strncasecmp (const char *__s1, const char *__s2, size_t __n)
     noexcept (true) __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2)));






extern int strcasecmp_l (const char *__s1, const char *__s2, locale_t __loc)
     noexcept (true) __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2, 3)));



extern int strncasecmp_l (const char *__s1, const char *__s2,
     size_t __n, locale_t __loc)
     noexcept (true) __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2, 4)));


}
# 463 "/usr/include/string.h" 2 3 4



extern void explicit_bzero (void *__s, size_t __n) noexcept (true) __attribute__ ((__nonnull__ (1)))
    __attribute__ ((__access__ (__write_only__, 1, 2)));



extern char *strsep (char **__restrict __stringp,
       const char *__restrict __delim)
     noexcept (true) __attribute__ ((__nonnull__ (1, 2)));




extern char *strsignal (int __sig) noexcept (true);



extern const char *sigabbrev_np (int __sig) noexcept (true);


extern const char *sigdescr_np (int __sig) noexcept (true);



extern char *__stpcpy (char *__restrict __dest, const char *__restrict __src)
     noexcept (true) __attribute__ ((__nonnull__ (1, 2)));
extern char *stpcpy (char *__restrict __dest, const char *__restrict __src)
     noexcept (true) __attribute__ ((__nonnull__ (1, 2)));



extern char *__stpncpy (char *__restrict __dest,
   const char *__restrict __src, size_t __n)
     noexcept (true) __attribute__ ((__nonnull__ (1, 2)));
extern char *stpncpy (char *__restrict __dest,
        const char *__restrict __src, size_t __n)
     noexcept (true) __attribute__ ((__nonnull__ (1, 2)));




extern size_t strlcpy (char *__restrict __dest,
         const char *__restrict __src, size_t __n)
  noexcept (true) __attribute__ ((__nonnull__ (1, 2))) __attribute__ ((__access__ (__write_only__, 1, 3)));



extern size_t strlcat (char *__restrict __dest,
         const char *__restrict __src, size_t __n)
  noexcept (true) __attribute__ ((__nonnull__ (1, 2))) __attribute__ ((__access__ (__read_write__, 1, 3)));




extern int strverscmp (const char *__s1, const char *__s2)
     noexcept (true) __attribute__ ((__pure__)) __attribute__ ((__nonnull__ (1, 2)));


extern char *strfry (char *__string) noexcept (true) __attribute__ ((__nonnull__ (1)));


extern void *memfrob (void *__s, size_t __n) noexcept (true) __attribute__ ((__nonnull__ (1)))
    __attribute__ ((__access__ (__read_write__, 1, 2)));







extern "C++" char *basename (char *__filename)
     noexcept (true) __asm ("basename") __attribute__ ((__nonnull__ (1)));
extern "C++" const char *basename (const char *__filename)
     noexcept (true) __asm ("basename") __attribute__ ((__nonnull__ (1)));
# 552 "/usr/include/string.h" 3 4
}
# 2 "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/Software/src/lib/uds_isotp/isotp.cpp" 2
# 1 "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/Software/src/lib/uds_isotp/isotp.h" 1



# 1 "/usr/lib/gcc/x86_64-linux-gnu/14/include/stdint.h" 1 3 4
# 9 "/usr/lib/gcc/x86_64-linux-gnu/14/include/stdint.h" 3 4
# 1 "/usr/include/stdint.h" 1 3 4
# 26 "/usr/include/stdint.h" 3 4
# 1 "/usr/include/x86_64-linux-gnu/bits/libc-header-start.h" 1 3 4
# 27 "/usr/include/stdint.h" 2 3 4
# 1 "/usr/include/x86_64-linux-gnu/bits/types.h" 1 3 4
# 27 "/usr/include/x86_64-linux-gnu/bits/types.h" 3 4
# 1 "/usr/include/x86_64-linux-gnu/bits/wordsize.h" 1 3 4
# 28 "/usr/include/x86_64-linux-gnu/bits/types.h" 2 3 4
# 1 "/usr/include/x86_64-linux-gnu/bits/timesize.h" 1 3 4
# 19 "/usr/include/x86_64-linux-gnu/bits/timesize.h" 3 4
# 1 "/usr/include/x86_64-linux-gnu/bits/wordsize.h" 1 3 4
# 20 "/usr/include/x86_64-linux-gnu/bits/timesize.h" 2 3 4
# 29 "/usr/include/x86_64-linux-gnu/bits/types.h" 2 3 4


typedef unsigned char __u_char;
typedef unsigned short int __u_short;
typedef unsigned int __u_int;
typedef unsigned long int __u_long;


typedef signed char __int8_t;
typedef unsigned char __uint8_t;
typedef signed short int __int16_t;
typedef unsigned short int __uint16_t;
typedef signed int __int32_t;
typedef unsigned int __uint32_t;

typedef signed long int __int64_t;
typedef unsigned long int __uint64_t;






typedef __int8_t __int_least8_t;
typedef __uint8_t __uint_least8_t;
typedef __int16_t __int_least16_t;
typedef __uint16_t __uint_least16_t;
typedef __int32_t __int_least32_t;
typedef __uint32_t __uint_least32_t;
typedef __int64_t __int_least64_t;
typedef __uint64_t __uint_least64_t;



typedef long int __quad_t;
typedef unsigned long int __u_quad_t;







typedef long int __intmax_t;
typedef unsigned long int __uintmax_t;
# 141 "/usr/include/x86_64-linux-gnu/bits/types.h" 3 4
# 1 "/usr/include/x86_64-linux-gnu/bits/typesizes.h" 1 3 4
# 142 "/usr/include/x86_64-linux-gnu/bits/types.h" 2 3 4
# 1 "/usr/include/x86_64-linux-gnu/bits/time64.h" 1 3 4
# 143 "/usr/include/x86_64-linux-gnu/bits/types.h" 2 3 4


typedef unsigned long int __dev_t;
typedef unsigned int __uid_t;
typedef unsigned int __gid_t;
typedef unsigned long int __ino_t;
typedef unsigned long int __ino64_t;
typedef unsigned int __mode_t;
typedef unsigned long int __nlink_t;
typedef long int __off_t;
typedef long int __off64_t;
typedef int __pid_t;
typedef struct { int __val[2]; } __fsid_t;
typedef long int __clock_t;
typedef unsigned long int __rlim_t;
typedef unsigned long int __rlim64_t;
typedef unsigned int __id_t;
typedef long int __time_t;
typedef unsigned int __useconds_t;
typedef long int __suseconds_t;
typedef long int __suseconds64_t;

typedef int __daddr_t;
typedef int __key_t;


typedef int __clockid_t;


typedef void * __timer_t;


typedef long int __blksize_t;




typedef long int __blkcnt_t;
typedef long int __blkcnt64_t;


typedef unsigned long int __fsblkcnt_t;
typedef unsigned long int __fsblkcnt64_t;


typedef unsigned long int __fsfilcnt_t;
typedef unsigned long int __fsfilcnt64_t;


typedef long int __fsword_t;

typedef long int __ssize_t;


typedef long int __syscall_slong_t;

typedef unsigned long int __syscall_ulong_t;



typedef __off64_t __loff_t;
typedef char *__caddr_t;


typedef long int __intptr_t;


typedef unsigned int __socklen_t;




typedef int __sig_atomic_t;
# 28 "/usr/include/stdint.h" 2 3 4
# 1 "/usr/include/x86_64-linux-gnu/bits/wchar.h" 1 3 4
# 29 "/usr/include/stdint.h" 2 3 4
# 1 "/usr/include/x86_64-linux-gnu/bits/wordsize.h" 1 3 4
# 30 "/usr/include/stdint.h" 2 3 4




# 1 "/usr/include/x86_64-linux-gnu/bits/stdint-intn.h" 1 3 4
# 24 "/usr/include/x86_64-linux-gnu/bits/stdint-intn.h" 3 4
typedef __int8_t int8_t;
typedef __int16_t int16_t;
typedef __int32_t int32_t;
typedef __int64_t int64_t;
# 35 "/usr/include/stdint.h" 2 3 4


# 1 "/usr/include/x86_64-linux-gnu/bits/stdint-uintn.h" 1 3 4
# 24 "/usr/include/x86_64-linux-gnu/bits/stdint-uintn.h" 3 4
typedef __uint8_t uint8_t;
typedef __uint16_t uint16_t;
typedef __uint32_t uint32_t;
typedef __uint64_t uint64_t;
# 38 "/usr/include/stdint.h" 2 3 4



# 1 "/usr/include/x86_64-linux-gnu/bits/stdint-least.h" 1 3 4
# 25 "/usr/include/x86_64-linux-gnu/bits/stdint-least.h" 3 4
typedef __int_least8_t int_least8_t;
typedef __int_least16_t int_least16_t;
typedef __int_least32_t int_least32_t;
typedef __int_least64_t int_least64_t;


typedef __uint_least8_t uint_least8_t;
typedef __uint_least16_t uint_least16_t;
typedef __uint_least32_t uint_least32_t;
typedef __uint_least64_t uint_least64_t;
# 42 "/usr/include/stdint.h" 2 3 4





typedef signed char int_fast8_t;

typedef long int int_fast16_t;
typedef long int int_fast32_t;
typedef long int int_fast64_t;
# 60 "/usr/include/stdint.h" 3 4
typedef unsigned char uint_fast8_t;

typedef unsigned long int uint_fast16_t;
typedef unsigned long int uint_fast32_t;
typedef unsigned long int uint_fast64_t;
# 76 "/usr/include/stdint.h" 3 4
typedef long int intptr_t;


typedef unsigned long int uintptr_t;
# 90 "/usr/include/stdint.h" 3 4
typedef __intmax_t intmax_t;
typedef __uintmax_t uintmax_t;
# 10 "/usr/lib/gcc/x86_64-linux-gnu/14/include/stdint.h" 2 3 4
# 5 "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/Software/src/lib/uds_isotp/isotp.h" 2
# 1 "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/Software/src/lib/uds_isotp/isotp_config.h" 1
# 6 "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/Software/src/lib/uds_isotp/isotp.h" 2


# 7 "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/Software/src/lib/uds_isotp/isotp.h"
enum isotp_tatype {
  ISOTP_TATYPE_PHYSICAL = 0,
  ISOTP_TATYPE_FUNCTIONAL,
};


enum isotp_addrmode {
  ISOTP_ADDRMODE_NORMAL = 0,
  ISOTP_ADDRMODE_EXTENDED = 1,
};
# 32 "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/Software/src/lib/uds_isotp/isotp.h"
class IsoTp {
 public:
# 43 "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/Software/src/lib/uds_isotp/isotp.h"
  void isotp_init(uint32_t tx_id,
                  isotp_addrmode addrmode = ISOTP_ADDRMODE_NORMAL,
                  uint8_t tx_addr = 0x00,
                  uint8_t rx_addr = 0x00);


  void isotp_send(const uint8_t* data, int len);


  void isotp_receive(const uint8_t* can_data, uint8_t can_dlc, isotp_tatype tatype);


  void isotp_poll();


  bool isotp_is_busy() const;

 protected:

  virtual void on_isotp_can_tx(uint32_t can_id, const uint8_t* can_data, uint8_t can_dlc) = 0;


  virtual void on_isotp_rx_complete(const uint8_t* data, int len, isotp_tatype tatype) = 0;

 private:
  struct TpCon {
    int idx = 0;
    int len = 0;
    int state = 0;
    uint8_t bs = 0;
    uint8_t sn = 0;
    uint8_t buf[512] = {};
  };

  struct FcOpts {
    uint8_t bs = 0;
    uint8_t stmin = 0;
  };

  TpCon _rx{}, _tx{};
  FcOpts _rxfc{}, _txfc{};
  uint8_t _tx_wft = 0;
  isotp_tatype _tatype = ISOTP_TATYPE_PHYSICAL;
  uint32_t _rxtimer = 0;
  uint32_t _txtimer = 0;
  uint32_t _tx_id = 0;
  isotp_addrmode _addrmode = ISOTP_ADDRMODE_NORMAL;
  uint8_t _tx_addr = 0;
  uint8_t _rx_addr = 0;

  uint8_t addr_off() const { return (_addrmode == ISOTP_ADDRMODE_EXTENDED) ? 1 : 0; }

  void send_fc(uint8_t flowstatus);
  void rcv_fc(const uint8_t* can_data, uint8_t can_dlc);
  void rcv_sf(const uint8_t* can_data, uint8_t can_dlc);
  void rcv_ff(const uint8_t* can_data, uint8_t can_dlc);
  void rcv_cf(const uint8_t* can_data, uint8_t can_dlc);
  void do_send_sf();
  void do_send_ff();
  void do_send_cf();
};
# 3 "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/Software/src/lib/uds_isotp/isotp.cpp" 2
# 21 "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/Software/src/lib/uds_isotp/isotp.cpp"
enum {
  ISOTP_IDLE = 0,
  ISOTP_WAIT_FIRST_FC,
  ISOTP_WAIT_FC,
  ISOTP_WAIT_DATA,
  ISOTP_SENDING
};





void IsoTp::send_fc(uint8_t flowstatus) {
  uint8_t off = addr_off();
  uint8_t can_data[8] = {0};
  if (off) can_data[0] = _tx_addr;
  can_data[off + 0] = 0x30 | flowstatus;
  can_data[off + 1] = _rxfc.bs;
  can_data[off + 2] = _rxfc.stmin;
  memset(&can_data[off + 3], 0x55, 8 - off - 3);
  on_isotp_can_tx(_tx_id, can_data, 8);
  _rx.bs = 0;
  _rxtimer = 100;
}

void IsoTp::rcv_fc(const uint8_t* can_data, uint8_t can_dlc) {
  uint8_t off = addr_off();
  if (_tx.state == ISOTP_WAIT_FC || _tx.state == ISOTP_WAIT_FIRST_FC) {
    _txtimer = 0;
    if (can_dlc >= 3 + off) {
      if (_tx.state == ISOTP_WAIT_FIRST_FC) {
        _txfc.bs = can_data[off + 1];
        _txfc.stmin = can_data[off + 2];
        if ((_txfc.stmin > 0x7F) && ((_txfc.stmin < 0xF1) || (_txfc.stmin > 0xF9))) {
          _txfc.stmin = 0x7F;
        }
        if (0xF1 <= _txfc.stmin && _txfc.stmin <= 0xF9) {

          _txfc.stmin = 1;
        }
        _tx.state = ISOTP_WAIT_FC;
      }
      switch (can_data[off] & 0x0F) {
        case 0:
          _tx.bs = 0;
          _tx_wft = 0;
          _tx.state = ISOTP_SENDING;
          _txtimer = _txfc.stmin;
          break;
        case 1:
          if (_tx_wft++ >= 1) {
            _tx.state = ISOTP_IDLE;
          } else {
            _txtimer = 100;
          }
          break;
        case 2:
        default:
          _tx.state = ISOTP_IDLE;
          break;
      }
    } else {
      _tx.state = ISOTP_IDLE;
    }
  }
}

void IsoTp::rcv_sf(const uint8_t* can_data, uint8_t can_dlc) {
  uint8_t off = addr_off();
  uint8_t sf_pci_size = 1;
  _rxtimer = 0;
  _rx.state = ISOTP_IDLE;
  _rx.len = (can_data[off] & 0x0F);
  if (_rx.len == 0) {

    sf_pci_size = 1 + 1;
    _rx.len = can_data[off + 1];
  }
  if (0 < _rx.len && _rx.len <= can_dlc - sf_pci_size - off) {
    _rx.idx = 0;
    for (int i = off + sf_pci_size; i < off + sf_pci_size + _rx.len; i++) {
      _rx.buf[_rx.idx++] = can_data[i];
    }
    on_isotp_rx_complete(_rx.buf, _rx.len, _tatype);
  }
}

void IsoTp::rcv_ff(const uint8_t* can_data, uint8_t can_dlc) {
  uint8_t off = addr_off();
  _rxtimer = 0;
  _rx.state = ISOTP_IDLE;
  _rx.len = (can_data[off] & 0x0F) << 8;
  _rx.len += can_data[off + 1];

  if (_rx.len > 7 - off) {
    if (_rx.len <= 512) {
      _rx.idx = 0;
      for (int i = off + 2; i < can_dlc; i++) {
        _rx.buf[_rx.idx++] = can_data[i];
      }
      _rx.sn = 1;
      _rx.state = ISOTP_WAIT_DATA;
      send_fc(0);
    } else {
      send_fc(2);
    }
  }
}

void IsoTp::rcv_cf(const uint8_t* can_data, uint8_t can_dlc) {
  uint8_t off = addr_off();
  if (_rx.state == ISOTP_WAIT_DATA) {
    _rxtimer = 0;
    if ((can_data[off] & 0x0F) == _rx.sn) {
      _rx.sn++;
      if (_rx.sn > 15) {
        _rx.sn = 0;
      }
      for (int i = off + 1; i < can_dlc && _rx.idx < _rx.len; i++) {
        _rx.buf[_rx.idx++] = can_data[i];
      }
      if (_rx.idx < _rx.len) {
        if (!_rxfc.bs || ++_rx.bs < _rxfc.bs) {
          _rxtimer = 100;
        } else {
          send_fc(0);
        }
      } else {
        on_isotp_rx_complete(_rx.buf, _rx.len, _tatype);
        _rx.state = ISOTP_IDLE;
      }
    } else {
      _rx.state = ISOTP_IDLE;
    }
  }
}

void IsoTp::do_send_sf() {
  uint8_t off = addr_off();
  uint8_t can_data[8] = {0};
  if (off) can_data[0] = _tx_addr;
  can_data[off] = 0x00 | _tx.len;
  for (int i = 0; i < _tx.len; i++) {
    can_data[off + 1 + i] = _tx.buf[_tx.idx++];
  }
  memset(&can_data[off + 1 + _tx.len], 0x55,
         8 - off - 1 - _tx.len);
  on_isotp_can_tx(_tx_id, can_data, 8);
  _tx.state = ISOTP_IDLE;
}

void IsoTp::do_send_ff() {
  uint8_t off = addr_off();
  uint8_t can_data[8] = {0};
  if (off) can_data[0] = _tx_addr;
  can_data[off + 0] = 0x10 | ((_tx.len >> 8) & 0x0F);
  can_data[off + 1] = _tx.len & 0xFF;
  for (int i = 0; i < 6 - off; i++) {
    can_data[off + 2 + i] = _tx.buf[_tx.idx++];
  }
  on_isotp_can_tx(_tx_id, can_data, 8);
  _tx.sn = 1;
  _tx.state = ISOTP_WAIT_FIRST_FC;
  _txtimer = 100;
}

void IsoTp::do_send_cf() {
  uint8_t off = addr_off();
  uint8_t remain = static_cast<uint8_t>(_tx.len - _tx.idx);
  uint8_t num = (remain < 7u - off) ? remain : 7u - off;
  uint8_t can_data[8] = {0};
  if (off) can_data[0] = _tx_addr;
  can_data[off] = 0x20 | _tx.sn++;
  if (_tx.sn > 15) {
    _tx.sn = 0;
  }
  _tx.bs++;
  for (int i = 0; i < num; i++) {
    can_data[off + 1 + i] = _tx.buf[_tx.idx++];
  }
  if (num < 7u - off) {
    memset(&can_data[off + 1 + num], 0x55, 7u - off - num);
  }
  on_isotp_can_tx(_tx_id, can_data, 8);
  if (_tx.idx < _tx.len) {
    if (_txfc.bs && _tx.bs >= _txfc.bs) {
      _tx.state = ISOTP_WAIT_FC;
      _txtimer = 100;
    } else {
      _txtimer = _txfc.stmin;
    }
  } else {
    _tx.state = ISOTP_IDLE;
  }
}





void IsoTp::isotp_init(uint32_t tx_id, isotp_addrmode addrmode, uint8_t tx_addr, uint8_t rx_addr) {
  _rx.state = ISOTP_IDLE;
  _tx.state = ISOTP_IDLE;
  _rxfc.bs = 8;
  _rxfc.stmin = 1;
  _rxtimer = 0;
  _txtimer = 0;
  _tx_id = tx_id;
  _addrmode = addrmode;
  _tx_addr = tx_addr;
  _rx_addr = rx_addr;
}

void IsoTp::isotp_send(const uint8_t* data, int len) {
  uint8_t off = addr_off();
  if (_tx.state == ISOTP_IDLE && len <= 512) {
    memcpy(_tx.buf, data, len);
    _tx.state = ISOTP_SENDING;
    _tx.len = len;
    _tx.idx = 0;
    if (len <= 7 - off) {
      do_send_sf();
    } else {
      do_send_ff();
    }
  }
}

void IsoTp::isotp_receive(const uint8_t* can_data, uint8_t can_dlc, isotp_tatype tatype) {
  uint8_t off = addr_off();

  if (off && can_data[0] != _rx_addr) return;
  uint8_t n_pci_type = can_data[off] & 0xF0;

  if ((n_pci_type == 0x30 && _rx.state == ISOTP_IDLE) ||
      (n_pci_type != 0x30 && _tx.state == ISOTP_IDLE)) {

    if (tatype == ISOTP_TATYPE_PHYSICAL || n_pci_type == 0x00) {
      _tatype = tatype;
      switch (n_pci_type) {
        case 0x30: rcv_fc(can_data, can_dlc); break;
        case 0x00: rcv_sf(can_data, can_dlc); break;
        case 0x10: rcv_ff(can_data, can_dlc); break;
        case 0x20: rcv_cf(can_data, can_dlc); break;
      }
    }
  }
}

void IsoTp::isotp_poll() {
  switch (_tx.state) {
    case ISOTP_WAIT_FC:
    case ISOTP_WAIT_FIRST_FC:
      if (_txtimer > 0) {
        _txtimer--;
        if (_txtimer == 0) {
          _tx.state = ISOTP_IDLE;
        }
      }
      break;
    case ISOTP_SENDING:
      if (_txfc.stmin) {
        if (_txtimer > 0) {
          _txtimer--;
          if (_txtimer == 0) {
            do_send_cf();
          }
        }
      } else {
        do_send_cf();
      }
      break;
    default:
      break;
  }

  switch (_rx.state) {
    case ISOTP_WAIT_DATA:
      if (_rxtimer > 0) {
        _rxtimer--;
        if (_rxtimer == 0) {
          _rx.state = ISOTP_IDLE;
        }
      }
      break;
    default:
      break;
  }
}

bool IsoTp::isotp_is_busy() const {
  return _rx.state != ISOTP_IDLE || _tx.state != ISOTP_IDLE;
}
