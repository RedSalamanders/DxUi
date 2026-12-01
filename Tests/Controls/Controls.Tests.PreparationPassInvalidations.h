#pragma once

// A measure invalidation raised during a preparation pass is never lost: a branch the walk already left is laid out by another
// turn, with layout scopes on and off, on the embedded and the window host.
void RunPreparationPassInvalidationTests();
