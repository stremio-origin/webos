#ifndef SB_EXITCARD_H
#define SB_EXITCARD_H
#include "core/app.h"
/* "Exit the app?" with Exit / Cancel (the focus on Cancel; Back is Cancel) */
extern Screen exitCard;
void exitcard_show(void);
int  exitcard_open(void);
#endif
