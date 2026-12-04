// Fill out your copyright notice in the Description page of Project Settings.

#include "Projectile/CS_TrailFXUtility.h"

#if WITH_EDITORONLY_DATA
#include "NiagaraDataInterface.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraScript.h"
#include "NiagaraSystem.h"
#endif

namespace CS_TrailFXUtility
{
	bool IsSplineDependent(const UNiagaraSystem* System)
	{
#if WITH_EDITORONLY_DATA
		if (!System)
		{
			return false;
		}

		static const FName SplineDIClassName(TEXT("NiagaraDataInterfaceSpline"));

		for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			const FVersionedNiagaraEmitter Versioned = Handle.GetInstance();
			const FVersionedNiagaraEmitterData* EmitterData = Versioned.GetEmitterData();
			if (!EmitterData)
			{
				continue;
			}

			TArray<UNiagaraScript*> Scripts;
			EmitterData->GetScripts(Scripts, /*bCompilableOnly=*/false, /*bEnabledOnly=*/false);

			for (const UNiagaraScript* Script : Scripts)
			{
				if (!Script)
				{
					continue;
				}

				for (const FNiagaraScriptDataInterfaceInfo& Info : Script->GetCachedDefaultDataInterfaces())
				{
					const UNiagaraDataInterface* DataInterface = Info.DataInterface;
					if (DataInterface && DataInterface->GetClass()->GetFName() == SplineDIClassName)
					{
						return true;
					}
				}
			}
		}

		return false;
#else
		// 打包版会裁掉数据接口的编译期缓存，探不到；运行时靠蓝图里勾好的开关。
		(void)System;
		return false;
#endif
	}
}
