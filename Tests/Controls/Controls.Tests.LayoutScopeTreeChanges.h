#pragma once

// Layout invalidation scopes (W6.3): an application changes the tree from every callback a preparation pass and the resolution of
// deferred assignments can reach, and assignments made during a pass are laid out in as many turns as the eager pass.
void RunLayoutScopeTreeChangeTests();
