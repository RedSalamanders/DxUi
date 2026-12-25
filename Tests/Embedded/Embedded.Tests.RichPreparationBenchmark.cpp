#include "Embedded.Tests.RichPreparationBenchmark.h"
#include "FailureHost.h"
#include <DxUi/Diagnostics.h>
int main()
{
    DxUi::Diagnostics::paintBoundsMark.store(false); // controls laid out tiny on purpose, and pictures compared
    DxUiSample::FailureHost::Host host;
    if (FAILED(host.StartBesideExecutable()))
        return 1;
    const DxUi::Failure::Scope failureScope;
    return RunRichPreparationBenchmark();
}
