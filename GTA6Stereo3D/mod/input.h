#pragma once
/* libScePad button mask. The caller chains the existing PadRead first. */
#define G6_UP 0x10u
#define G6_R3 0x04u
#define G6_COMBO (G6_UP | G6_R3)
struct g6_input { unsigned mode, latched; };
static inline unsigned g6_input_update(struct g6_input *s, unsigned buttons,
                                       int valid) {
    if (!valid) { s->latched=0; return buttons; }
    unsigned chord=buttons&G6_COMBO;
    if (!chord) s->latched=0;
    if (chord==G6_COMBO) {
        if (!s->latched) { s->mode^=1; s->latched=1; }
        return buttons&~G6_COMBO;
    }
    // Suppress the remaining member until BOTH are released, so releasing
    // one and pressing it again does not flip twice or leak a camera action.
    return s->latched ? buttons&~G6_COMBO : buttons;
}
