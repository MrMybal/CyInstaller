#include "cyi/context.hpp"

#include "cyi/error.hpp"

namespace cyi {

void CancellationToken::throw_if_cancelled() const
{
    if (cancelled_) throw Error(ExitCode::Cancelled, "operation cancelled");
}

} // namespace cyi
