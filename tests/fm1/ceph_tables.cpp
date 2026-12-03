// CEPH's wavetables for the tests: the ones the FM-1 has in its flash (fm1/app/tools/gen_ceph.py, run by CMake), given to
// the voices before any test.
#include "../../fm1/core/pocket.h"

namespace {
#include POCKET_CEPH_INC
static_assert(sizeof CEPH == 2u * PK_CEPH_LEN, "gen_ceph.py makes the tables the voice reads");
const bool given = (pk_ceph_tables(CEPH), true);
} // namespace
