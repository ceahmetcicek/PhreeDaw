// Stream 4 test runner. Individual suites register via PHREE_TEST in the
// other translation units of model/tests/.

#include "Test.h"

int main()
{
    return phree::test::runAll();
}
