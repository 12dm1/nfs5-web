/* HPNET1: an online race's shared state (runtime/pu_netrace.c) for pu_net.c, pu_ext.c, nettest.c and the pursuit (runtime/ext) */
#ifndef PU_NETRACE_H
#define PU_NETRACE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* how a car's race ended */
enum { NR_RACING, NR_FINISHED, NR_ARRESTED, NR_OUT, NR_COPS_WIN, NR_COPS_LOSE };

int pu_netrace_on(void);              /* an online race is on this PC */
int pu_net_driving(void);             /* this game runs the bots and the police of the online game */
int pu_netrace_kind(int car_index);   /* NR_*, as the car's owner says */
void pu_netrace_end(int kind);        /* the own race ends without a finish: NR_ARRESTED, NR_COPS_WIN, NR_COPS_LOSE */
int pu_netrace_over(void);            /* nobody races any more */
int pu_netrace_humans_racing(void);   /* the other players still racing */
void pu_net_stamp(uint32_t state);    /* after 004A0110: the tick the state belongs to */
void pu_netrace_mark(uint32_t buf, uint32_t car, int police);   /* a car state's own bytes: the wheels' slip */
void pu_netrace_remote(uint32_t car, int pulled);  /* a remote car's physics tick */
void pu_netrace_skid(uint32_t car);   /* before a car's skid sound */

/* runtime/ext/pur_pursuit_rules.cpp */
int pur_rules_arrested(int car_index);

#ifdef __cplusplus
}
#endif
#endif
