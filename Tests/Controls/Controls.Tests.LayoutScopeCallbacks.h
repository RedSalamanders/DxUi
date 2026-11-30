#pragma once

// Layout invalidation scopes (W6.3): assignments an application makes from its callbacks during and between preparation passes,
// owners whose layout keeps failing, and the Debug verification around them.
void RunLayoutScopeCallbackTests();
