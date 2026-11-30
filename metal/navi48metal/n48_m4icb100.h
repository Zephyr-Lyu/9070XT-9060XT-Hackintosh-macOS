#ifndef N48_M4ICB100_H
#define N48_M4ICB100_H
/* Identical unsigned membership predicate in host tests and emitted MSL.
 * Avoid begin+length overflow even for hostile GPU-produced range words. */
#define N48M100_SELECTED(begin,length,index,count) \
    ((begin)<=(count) && (length)<=(count)-(begin) && \
     (index)>=(begin) && (index)-(begin)<(length))
#define N48M100_STRING_INNER(x) #x
#define N48M100_STRING(x) N48M100_STRING_INNER(x)
#endif
