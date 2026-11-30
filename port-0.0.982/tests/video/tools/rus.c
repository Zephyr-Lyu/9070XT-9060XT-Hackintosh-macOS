// rus <pid> [seconds]: CPU of a process split into user and system time (proc_pid_rusage), and its wakeups, over an interval.
#include <libproc.h>
#include <sys/resource.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <mach/mach_time.h>
int main(int argc,char**argv){ if(argc<2)return 2; int pid=atoi(argv[1]); double s=argc>2?atof(argv[2]):5;
 mach_timebase_info_data_t tb; mach_timebase_info(&tb);
 struct rusage_info_v4 a,b; if(proc_pid_rusage(pid,RUSAGE_INFO_V4,(rusage_info_t*)&a)){perror("rusage");return 1;}
 usleep((useconds_t)(s*1e6)); proc_pid_rusage(pid,RUSAGE_INFO_V4,(rusage_info_t*)&b);
 double u=(double)(b.ri_user_time-a.ri_user_time)*tb.numer/tb.denom/1e9, k=(double)(b.ri_system_time-a.ri_system_time)*tb.numer/tb.denom/1e9;
 printf("pid %d over %.1f s: user %.1f %%  system %.1f %%  (pkg idle wakeups %llu, interrupt wakeups %llu)\n",pid,s,100*u/s,100*k/s,
   (unsigned long long)(b.ri_pkg_idle_wkups-a.ri_pkg_idle_wkups),(unsigned long long)(b.ri_interrupt_wkups-a.ri_interrupt_wkups)); return 0; }
