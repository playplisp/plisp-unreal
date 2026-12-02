#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Engine/EngineTypes.h"
#include "PlispSettings.generated.h"

/** Project Settings > Plugins > p'lisp. Stored in Config/DefaultGame.ini. */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "p'lisp"))
class PLISPRUNTIME_API UPlispSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/**
	 * A script that runs when play starts, on an invisible actor of its own: a scene script. Its begin-play can
	 * spawn the level's actors (ue/spawn) and its tick can run the game. Empty = none. The command line
	 * -PlispScene=<path> overrides it.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Startup", meta = (RelativeToGameDir, FilePathFilter = "plisp"))
	FFilePath StartupScript;

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
};
