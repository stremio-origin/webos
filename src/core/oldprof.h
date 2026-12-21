/* Stremio Claude: its profiles before 1.6 brought into the account's profiles, once (core/oldprof.c) */
#ifndef SB_OLDPROF_H
#define SB_OLDPROF_H
void oldprof_take(void);   /* before profiles_account_enter: an old list kept aside */
void oldprof_bring(void);  /* after it: each old profile made again, its library moved to its own file */
#endif
