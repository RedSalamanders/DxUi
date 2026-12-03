#pragma once

// Layout invalidation scopes on failure paths (W6.3): a measurement or an arrangement that ends without its result, the Debug
// verification's neutrality, the cost of a check that finds a change, popup hosts and assignments made from inside a layout.
void RunLayoutScopeFailureTests();
