/* TotalChatron by DarthPoti - intrinsecos de MSVC que usa
 * libobs/util/threading-windows.h y que MinGW no trae. Se incluye solo al
 * compilar para Windows con MinGW (build-windows.sh, -include). Sin esto,
 * os_atomic_load_* acabaria como "funcion de obs.dll" y OBS no cargaria
 * el plugin. */
#pragma once
#if defined(__MINGW32__) && !defined(_MSC_VER)
static inline int __iso_volatile_load32(const volatile int *p)
{
	return __atomic_load_n(p, __ATOMIC_SEQ_CST);
}
static inline char __iso_volatile_load8(const volatile char *p)
{
	return __atomic_load_n(p, __ATOMIC_SEQ_CST);
}
static inline char _tc_xchg8(volatile char *p, char v)
{
	return __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST);
}
#define _InterlockedExchange8 _tc_xchg8
#endif
