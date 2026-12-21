#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "RICTrainingAnimationsCommandlet.generated.h"

UCLASS()
class URICTrainingAnimationsCommandlet : public UCommandlet
{
    GENERATED_BODY()
public:
    virtual int32 Main(const FString& Params) override;
};
