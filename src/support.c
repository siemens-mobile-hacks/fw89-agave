// SPDX-License-Identifier: MIT
#include <math.h>
#include <stdlib.h>
#include <time.h>
#include <stdint.h>
void *__dso_handle;
int __aeabi_atexit(void *p, void (*fn)(void *), void *dso) {
	return 0;
}
void __cxa_pure_virtual(void) {
	abort();
}
long long atoll(const char *s) {
	return strtoll(s, NULL, 10);
}
double difftime(time_t a, time_t b) {
	return (double)a - (double)b;
}
float roundf(float v) {
	return round(v);
}
long lround(double v) {
	return (long)round(v);
}
long lroundf(float v) {
	return lround(v);
}
long lrint(double v) {
	return (long)rint(v);
}
float acosf(float v) {
	return acos(v);
}
float asinf(float v) {
	return asin(v);
}
float tanf(float v) {
	return tan(v);
}
double fmin(double a, double b) {
	return -fmax(-a, -b);
}
// This port never allocates a curl header list. The upstream handle has a
// conditional destructor for it even with the curl manager replaced.
struct curl_slist;
void curl_slist_free_all(struct curl_slist *list) {
	if (list)
		abort();
}
