#include "AmethystGitSourceControlChangelist.h"

#if ENGINE_MAJOR_VERSION == 5
FAmethystGitSourceControlChangelist FAmethystGitSourceControlChangelist::WorkingChangelist(TEXT("Working"), true);
FAmethystGitSourceControlChangelist FAmethystGitSourceControlChangelist::StagedChangelist(TEXT("Staged"), true);
#endif
