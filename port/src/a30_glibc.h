/*
 * a30_glibc.h - the two libm functions glibc 2.27 gave new default versions.
 *
 * The A30 runs glibc 2.23, while the cross toolchain's libm makes expf and
 * powf default to the 2.27 implementations.  The 2.4 versions are still in
 * the device's libm and are what the program must ask for; every source file
 * is compiled with this header in front when OS_A30 is on (CMakeLists.txt).
 * The x86-64 release does the same for pow/exp/log in glibc_227.h.
 */
#ifndef OS_A30_GLIBC_H
#define OS_A30_GLIBC_H

#if defined(__arm__) && defined(__linux__)
__asm__(".symver expf,expf@GLIBC_2.4");
__asm__(".symver powf,powf@GLIBC_2.4");
#endif

#endif
