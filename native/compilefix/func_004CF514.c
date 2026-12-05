/* USA 004CF514 (EU 004CF4EC): Model::setAlpha for model types 1 and 2 (vtables of 004D08D4
 * and 002C1754, slot +0x18): `vstr s0, [r0, #0x154]; bx lr`.
 * The callers use the model-type-0 signature 002C3EB4(model, u8 flag, float alpha): r1 carries
 * the flag, s0 the alpha. This variant ignores r1, so the matched source took (model, alpha) and
 * read alpha from the second argument word: a native call with the flag stored the flag (0 ->
 * 0.0f) as the alpha and hid the model. Fix: the shared three-argument signature. The ARM
 * leaves r0 unchanged, so the model is returned, as the generated thunk did. Confidence: high. */
#include "../route/route.h"

uint32_t func_004CF514(char *model, uint32_t flag, float alpha)
{
    (void)flag;
    RF(model, 0x154, float) = alpha;
    return GPTR_OF(model);
}
