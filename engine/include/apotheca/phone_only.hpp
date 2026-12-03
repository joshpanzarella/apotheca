#pragma once
// PHONE-ONLY KINDS (docs/plans/iphone-plan.md, section 4; docs/plans/shapetaker-ports-plan.md).
//
// An instrument or effect made for the phone's speed (CLAIRAUDIENT, INVOLUTION: the Shapetaker ports) has
// its own appended id like any other, and is in EVERY build: the desk's and the handheld's too, so the
// tests run it and a song from the phone opens. What differs is whether the lists a player picks from
// OFFER it: only where offerPhoneOnly() is true. That is the phone's build (APOTHECA_PHONE, set by the
// iOS project when there is one), and anything that asks for it (a test; APOTHECA_PHONE_KINDS=1 in the desk's environment, for stills).
// The handheld never asks: it does not offer them. What the handheld does with one a song brings (the
// plan's FREEZE: the phone prints it) is batch 5 of the iPhone plan, not built.
//
// Read on the app's thread only (the lists); the audio thread never asks.

namespace apotheca {

bool offerPhoneOnly();
// Turns the offer on or off for the rest of the run (a test, a desk flag). The lists follow at once.
void setOfferPhoneOnly(bool offer);

} // namespace apotheca
