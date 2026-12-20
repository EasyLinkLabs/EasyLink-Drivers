#include "../Shared/Frame.h"

// Reject unsigned builds, unknown teams and clients with missing identities.
bool ELTrustedProcess(int32_t pid, const char *team);
