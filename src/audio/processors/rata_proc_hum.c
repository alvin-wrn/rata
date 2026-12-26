/* Hum Removal: the node around rata_dehum.c. No delay: the dry signal is not needed, Amount
   already says how much of the hum goes. */

#include "rata_fx_family.h"
#include "rata_proc.h"
#include "audio/rata_dehum.h"

#include <math.h>

typedef char kChkHumMains[((int)RATA_HUMM_AUTO == (int)RATA_DEHUM_AUTO && (int)RATA_HUMM_50 == (int)RATA_DEHUM_50 && (int)RATA_HUMM_60 == (int)RATA_DEHUM_60) ? 1 : -1];

void* rata_hum_create(uint32_t sr) { return rata_dehum_create(sr); }
void  rata_hum_destroy(void* p)    { rata_dehum_destroy((RataDehum*)p); }
void  rata_hum_reset(void* p)      { rata_dehum_reset((RataDehum*)p); }

void rata_hum_process(void* p, const RataFxSettings* fx, float* lr, uint32_t n)
{
    if (!p || !fx) return;
    RataDehumParams q;
    q.mains     = (int)lroundf(rata_proc_clampf(fx->val[RATA_HUM_MAINS], 0.0f, 2.0f));
    q.amount    = rata_proc_clampf(fx->val[RATA_HUM_AMOUNT] * 0.01f, 0.0f, 1.0f);
    q.up_to_hz  = fx->val[RATA_HUM_UPTO];
    q.follow_ms = fx->val[RATA_HUM_FOLLOW];
    q.hold      = fx->val[RATA_HUM_HOLD] >= 0.5f;
    q.listen    = fx->val[RATA_HUM_LISTEN] >= 0.5f;
    rata_dehum_process((RataDehum*)p, &q, lr, n);
}

void rata_hum_status(const void* p, float* hz, float* db, bool* hold)
{
    RataDehumStatus s = { 0.0f, -200.0f, false };
    if (p) rata_dehum_status((const RataDehum*)p, &s);
    *hz = s.hz; *db = s.hum_db; *hold = s.playing;
}
