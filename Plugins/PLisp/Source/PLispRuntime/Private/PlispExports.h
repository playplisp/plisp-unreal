#pragma once

#include "CoreMinimal.h"
#include "PlispComponent.h"

namespace Plisp
{
	/** "max-speed" -> "MaxSpeed": the Details panel's property name for a script's export. */
	FString ExportPropName(const FString& Key);

#if WITH_EDITOR
	/**
	 * Read a script's exports from its source text with the reader only (plisp.unreal.exports/describe in a small
	 * instance of its own that runs nothing else): a bag of the defaults, one info per export, and the lines it
	 * could not take. False if p'lisp is not available.
	 */
	bool ReadExports(const FString& Src, FInstancedPropertyBag& OutDefaults, TArray<FPlispExportInfo>& OutInfo,
		TArray<FString>& OutErrors);

	/** Free the reader's instance (module shutdown). */
	void ShutdownExportReader();
#endif
}
