#pragma once

#include "CoreMinimal.h"

THIRD_PARTY_INCLUDES_START
#include "plisp.h"
#include "plisp_nrepl.h"
THIRD_PARTY_INCLUDES_END

PLISPRUNTIME_API DECLARE_LOG_CATEGORY_EXTERN(LogPlisp, Log, All);

namespace Plisp
{
	/** True once the module loaded the shared library. */
	PLISPRUNTIME_API bool IsLibraryLoaded();
}
