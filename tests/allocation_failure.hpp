#pragma once

namespace kinoko::test {
// Fail one scalar new on this thread after N successes. Negative disables it.
extern thread_local int allocations_before_failure;
}
