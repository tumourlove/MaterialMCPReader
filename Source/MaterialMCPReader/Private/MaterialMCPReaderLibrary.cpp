#include "MaterialMCPReaderLibrary.h"

#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionParameter.h"
#include "Materials/MaterialExpressionTextureBase.h"
#include "Materials/MaterialExpressionTextureSampleParameter.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialFunctionMaterialLayer.h"
#include "Materials/MaterialFunctionMaterialLayerBlend.h"
#include "Materials/MaterialExpressionFunctionInput.h"
#include "Materials/MaterialExpressionFunctionOutput.h"
#include "MaterialExpressionIO.h"
#include "EditorAssetLibrary.h"
#include "MaterialEditingLibrary.h"
#include "Editor.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/UnrealType.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformFileManager.h"
#include "ObjectTools.h"
#include "ImageUtils.h"

UMaterial* UMaterialMCPReaderLibrary::LoadBaseMaterial(const FString& AssetPath)
{
    UObject* LoadedAsset = UEditorAssetLibrary::LoadAsset(AssetPath);
    if (!LoadedAsset)
    {
        return nullptr;
    }
    return Cast<UMaterial>(LoadedAsset);
}

FString UMaterialMCPReaderLibrary::MakeErrorJson(const FString& ErrorMessage)
{
    auto ResultJson = MakeShared<FJsonObject>();
    ResultJson->SetBoolField(TEXT("success"), false);
    ResultJson->SetStringField(TEXT("error"), ErrorMessage);

    FString Output;
    auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Output);
    FJsonSerializer::Serialize(ResultJson, Writer);
    return Output;
}

TSharedPtr<FJsonObject> UMaterialMCPReaderLibrary::SerializeExpression(const UMaterialExpression* Expression)
{
    auto ExprJson = MakeShared<FJsonObject>();

    ExprJson->SetStringField(TEXT("name"), Expression->GetName());
    ExprJson->SetStringField(TEXT("class"), Expression->GetClass()->GetName());
    ExprJson->SetNumberField(TEXT("pos_x"), Expression->MaterialExpressionEditorX);
    ExprJson->SetNumberField(TEXT("pos_y"), Expression->MaterialExpressionEditorY);

    // UMaterialExpressionTextureSampleParameter inherits from both Parameter and TextureBase,
    // so check it first to capture both parameter_name and texture.
    if (const auto* TexSampleParam = Cast<UMaterialExpressionTextureSampleParameter>(Expression))
    {
        ExprJson->SetStringField(TEXT("parameter_name"), TexSampleParam->ParameterName.ToString());
        if (TexSampleParam->Texture)
        {
            ExprJson->SetStringField(TEXT("texture"), TexSampleParam->Texture->GetPathName());
        }
    }
    else if (const auto* Param = Cast<UMaterialExpressionParameter>(Expression))
    {
        ExprJson->SetStringField(TEXT("parameter_name"), Param->ParameterName.ToString());
    }
    else if (const auto* TexBase = Cast<UMaterialExpressionTextureBase>(Expression))
    {
        if (TexBase->Texture)
        {
            ExprJson->SetStringField(TEXT("texture"), TexBase->Texture->GetPathName());
        }
    }

    if (const auto* Custom = Cast<UMaterialExpressionCustom>(Expression))
    {
        FString CodePreview = Custom->Code.Left(100);
        ExprJson->SetStringField(TEXT("code"), CodePreview);
    }

    if (const auto* Comment = Cast<UMaterialExpressionComment>(Expression))
    {
        ExprJson->SetStringField(TEXT("text"), Comment->Text);
    }

    if (const auto* FuncCall = Cast<UMaterialExpressionMaterialFunctionCall>(Expression))
    {
        if (FuncCall->MaterialFunction)
        {
            ExprJson->SetStringField(TEXT("function"), FuncCall->MaterialFunction->GetPathName());
        }
    }

    return ExprJson;
}

FString UMaterialMCPReaderLibrary::GetAllExpressions(const FString& AssetPath)
{
    auto ResultJson = MakeShared<FJsonObject>();

    UMaterial* Mat = LoadBaseMaterial(AssetPath);
    if (!Mat)
    {
        return MakeErrorJson(FString::Printf(TEXT("Failed to load base material at '%s'"), *AssetPath));
    }

    TArray<TSharedPtr<FJsonValue>> ExpressionsArray;

    TConstArrayView<TObjectPtr<UMaterialExpression>> Expressions = Mat->GetExpressions();
    for (const TObjectPtr<UMaterialExpression>& Expr : Expressions)
    {
        if (Expr)
        {
            TSharedPtr<FJsonObject> ExprJson = SerializeExpression(Expr);
            ExpressionsArray.Add(MakeShared<FJsonValueObject>(ExprJson));
        }
    }

    ResultJson->SetBoolField(TEXT("success"), true);
    ResultJson->SetStringField(TEXT("asset_path"), AssetPath);
    ResultJson->SetNumberField(TEXT("expression_count"), ExpressionsArray.Num());
    ResultJson->SetArrayField(TEXT("expressions"), ExpressionsArray);

    FString Output;
    auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Output);
    FJsonSerializer::Serialize(ResultJson, Writer);
    return Output;
}

// ============================================================================
// Task 3: GetExpressionDetails
// ============================================================================

FString UMaterialMCPReaderLibrary::GetExpressionDetails(const FString& AssetPath, const FString& ExpressionName)
{
    UMaterial* Mat = LoadBaseMaterial(AssetPath);
    if (!Mat)
    {
        return MakeErrorJson(FString::Printf(TEXT("Failed to load base material at '%s'"), *AssetPath));
    }

    // Find the expression by name
    UMaterialExpression* FoundExpr = nullptr;
    TConstArrayView<TObjectPtr<UMaterialExpression>> Expressions = Mat->GetExpressions();
    for (const TObjectPtr<UMaterialExpression>& Expr : Expressions)
    {
        if (Expr && Expr->GetName() == ExpressionName)
        {
            FoundExpr = Expr;
            break;
        }
    }

    if (!FoundExpr)
    {
        return MakeErrorJson(FString::Printf(TEXT("Expression '%s' not found in material '%s'"), *ExpressionName, *AssetPath));
    }

    auto ResultJson = MakeShared<FJsonObject>();
    ResultJson->SetBoolField(TEXT("success"), true);
    ResultJson->SetStringField(TEXT("asset_path"), AssetPath);
    ResultJson->SetStringField(TEXT("expression_name"), ExpressionName);
    ResultJson->SetStringField(TEXT("class"), FoundExpr->GetClass()->GetName());

    // Serialize ALL UProperties via reflection
    auto PropsJson = MakeShared<FJsonObject>();
    for (TFieldIterator<FProperty> PropIt(FoundExpr->GetClass()); PropIt; ++PropIt)
    {
        FProperty* Prop = *PropIt;
        if (!Prop || Prop->HasAnyPropertyFlags(CPF_Transient | CPF_DuplicateTransient))
        {
            continue;
        }
        FString ValueStr;
        const void* ValuePtr = Prop->ContainerPtrToValuePtr<void>(FoundExpr);
        Prop->ExportTextItem_Direct(ValueStr, ValuePtr, nullptr, nullptr, PPF_None);
        if (!ValueStr.IsEmpty())
        {
            PropsJson->SetStringField(Prop->GetName(), ValueStr);
        }
    }
    ResultJson->SetObjectField(TEXT("properties"), PropsJson);

    // List input pins
    TArray<TSharedPtr<FJsonValue>> InputsArray;
    for (int32 i = 0; ; ++i)
    {
        FExpressionInput* Input = FoundExpr->GetInput(i);
        if (!Input)
        {
            break;
        }

        auto InputJson = MakeShared<FJsonObject>();
        InputJson->SetStringField(TEXT("name"), FoundExpr->GetInputName(i).ToString());
        InputJson->SetBoolField(TEXT("connected"), Input->Expression != nullptr);
        if (Input->Expression)
        {
            InputJson->SetStringField(TEXT("connected_to"), Input->Expression->GetName());
            InputJson->SetNumberField(TEXT("output_index"), Input->OutputIndex);
        }
        InputsArray.Add(MakeShared<FJsonValueObject>(InputJson));
    }
    ResultJson->SetArrayField(TEXT("inputs"), InputsArray);

    // List output pins
    TArray<TSharedPtr<FJsonValue>> OutputsArray;
    const TArray<FExpressionOutput>& Outputs = FoundExpr->Outputs;
    for (int32 i = 0; i < Outputs.Num(); ++i)
    {
        auto OutputJson = MakeShared<FJsonObject>();
        OutputJson->SetStringField(TEXT("name"), Outputs[i].OutputName.ToString());
        OutputJson->SetNumberField(TEXT("index"), i);
        OutputsArray.Add(MakeShared<FJsonValueObject>(OutputJson));
    }
    ResultJson->SetArrayField(TEXT("outputs"), OutputsArray);

    FString Output;
    auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Output);
    FJsonSerializer::Serialize(ResultJson, Writer);
    return Output;
}

// ============================================================================
// Task 4: GetFullConnectionGraph
// ============================================================================

FString UMaterialMCPReaderLibrary::GetFullConnectionGraph(const FString& AssetPath)
{
    UMaterial* Mat = LoadBaseMaterial(AssetPath);
    if (!Mat)
    {
        return MakeErrorJson(FString::Printf(TEXT("Failed to load base material at '%s'"), *AssetPath));
    }

    TArray<TSharedPtr<FJsonValue>> ConnectionsArray;
    TConstArrayView<TObjectPtr<UMaterialExpression>> Expressions = Mat->GetExpressions();

    // Iterate all expressions and their inputs to build the connection list
    for (const TObjectPtr<UMaterialExpression>& Expr : Expressions)
    {
        if (!Expr)
        {
            continue;
        }

        for (int32 i = 0; ; ++i)
        {
            FExpressionInput* Input = Expr->GetInput(i);
            if (!Input)
            {
                break;
            }

            if (!Input->Expression)
            {
                continue;
            }

            auto ConnJson = MakeShared<FJsonObject>();
            ConnJson->SetStringField(TEXT("from"), Input->Expression->GetName());
            ConnJson->SetNumberField(TEXT("from_output_index"), Input->OutputIndex);

            // Get the output pin name from the source expression
            FString FromOutputName;
            const TArray<FExpressionOutput>& SourceOutputs = Input->Expression->Outputs;
            if (SourceOutputs.IsValidIndex(Input->OutputIndex))
            {
                FromOutputName = SourceOutputs[Input->OutputIndex].OutputName.ToString();
            }
            ConnJson->SetStringField(TEXT("from_output"), FromOutputName);

            ConnJson->SetStringField(TEXT("to"), Expr->GetName());
            ConnJson->SetStringField(TEXT("to_input"), Expr->GetInputName(i).ToString());

            ConnectionsArray.Add(MakeShared<FJsonValueObject>(ConnJson));
        }
    }

    // Material output connections
    TArray<TSharedPtr<FJsonValue>> MaterialOutputsArray;

    struct FMaterialOutputEntry
    {
        EMaterialProperty Property;
        const TCHAR* Name;
    };

    static const FMaterialOutputEntry MaterialProperties[] =
    {
        { MP_BaseColor,              TEXT("BaseColor") },
        { MP_Metallic,               TEXT("Metallic") },
        { MP_Specular,               TEXT("Specular") },
        { MP_Roughness,              TEXT("Roughness") },
        { MP_Anisotropy,             TEXT("Anisotropy") },
        { MP_EmissiveColor,          TEXT("EmissiveColor") },
        { MP_Opacity,                TEXT("Opacity") },
        { MP_OpacityMask,            TEXT("OpacityMask") },
        { MP_Normal,                 TEXT("Normal") },
        { MP_WorldPositionOffset,    TEXT("WorldPositionOffset") },
        { MP_SubsurfaceColor,        TEXT("SubsurfaceColor") },
        { MP_AmbientOcclusion,       TEXT("AmbientOcclusion") },
        { MP_Refraction,             TEXT("Refraction") },
        { MP_PixelDepthOffset,       TEXT("PixelDepthOffset") },
        { MP_ShadingModel,           TEXT("ShadingModel") },
    };

    for (const FMaterialOutputEntry& Entry : MaterialProperties)
    {
        FExpressionInput* Input = Mat->GetExpressionInputForProperty(Entry.Property);
        if (Input && Input->Expression)
        {
            auto OutJson = MakeShared<FJsonObject>();
            OutJson->SetStringField(TEXT("property"), Entry.Name);
            OutJson->SetStringField(TEXT("expression"), Input->Expression->GetName());
            OutJson->SetNumberField(TEXT("output_index"), Input->OutputIndex);
            MaterialOutputsArray.Add(MakeShared<FJsonValueObject>(OutJson));
        }
    }

    auto ResultJson = MakeShared<FJsonObject>();
    ResultJson->SetBoolField(TEXT("success"), true);
    ResultJson->SetStringField(TEXT("asset_path"), AssetPath);
    ResultJson->SetArrayField(TEXT("connections"), ConnectionsArray);
    ResultJson->SetArrayField(TEXT("material_outputs"), MaterialOutputsArray);

    FString Output;
    auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Output);
    FJsonSerializer::Serialize(ResultJson, Writer);
    return Output;
}

// ============================================================================
// Task 5: DisconnectExpression
// ============================================================================

FString UMaterialMCPReaderLibrary::DisconnectExpression(const FString& AssetPath, const FString& ExpressionName,
    const FString& InputName, bool bDisconnectOutputs)
{
    UMaterial* Mat = LoadBaseMaterial(AssetPath);
    if (!Mat)
    {
        return MakeErrorJson(FString::Printf(TEXT("Failed to load base material at '%s'"), *AssetPath));
    }

    // Find the target expression by name
    UMaterialExpression* TargetExpr = nullptr;
    TConstArrayView<TObjectPtr<UMaterialExpression>> Expressions = Mat->GetExpressions();
    for (const TObjectPtr<UMaterialExpression>& Expr : Expressions)
    {
        if (Expr && Expr->GetName() == ExpressionName)
        {
            TargetExpr = Expr;
            break;
        }
    }

    if (!TargetExpr)
    {
        return MakeErrorJson(FString::Printf(TEXT("Expression '%s' not found in material '%s'"), *ExpressionName, *AssetPath));
    }

    Mat->Modify();

    TArray<TSharedPtr<FJsonValue>> DisconnectedArray;
    int32 DisconnectCount = 0;

    if (!bDisconnectOutputs)
    {
        // Disconnect inputs on this node
        for (int32 i = 0; ; ++i)
        {
            FExpressionInput* Input = TargetExpr->GetInput(i);
            if (!Input)
            {
                break;
            }

            FString PinName = TargetExpr->GetInputName(i).ToString();

            // If InputName is empty, disconnect all; otherwise match by name
            if (InputName.IsEmpty() || PinName == InputName)
            {
                if (Input->Expression != nullptr)
                {
                    auto DisconnJson = MakeShared<FJsonObject>();
                    DisconnJson->SetStringField(TEXT("pin"), PinName);
                    DisconnJson->SetStringField(TEXT("was_connected_to"), Input->Expression->GetName());
                    DisconnectedArray.Add(MakeShared<FJsonValueObject>(DisconnJson));

                    Input->Expression = nullptr;
                    Input->OutputIndex = 0;
                    DisconnectCount++;
                }
            }
        }
    }
    else
    {
        // Disconnect all downstream references TO this node
        for (const TObjectPtr<UMaterialExpression>& Expr : Expressions)
        {
            if (!Expr)
            {
                continue;
            }

            for (int32 i = 0; ; ++i)
            {
                FExpressionInput* Input = Expr->GetInput(i);
                if (!Input)
                {
                    break;
                }

                if (Input->Expression == TargetExpr)
                {
                    auto DisconnJson = MakeShared<FJsonObject>();
                    DisconnJson->SetStringField(TEXT("expression"), Expr->GetName());
                    DisconnJson->SetStringField(TEXT("pin"), Expr->GetInputName(i).ToString());
                    DisconnectedArray.Add(MakeShared<FJsonValueObject>(DisconnJson));

                    Input->Expression = nullptr;
                    Input->OutputIndex = 0;
                    DisconnectCount++;
                }
            }
        }
    }

    auto ResultJson = MakeShared<FJsonObject>();
    ResultJson->SetBoolField(TEXT("success"), true);
    ResultJson->SetStringField(TEXT("asset_path"), AssetPath);
    ResultJson->SetArrayField(TEXT("disconnected"), DisconnectedArray);
    ResultJson->SetNumberField(TEXT("count"), DisconnectCount);

    FString Output;
    auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Output);
    FJsonSerializer::Serialize(ResultJson, Writer);
    return Output;
}

// ============================================================================
// Task 6: BeginMaterialTransaction / EndMaterialTransaction
// ============================================================================

void UMaterialMCPReaderLibrary::BeginMaterialTransaction(const FString& TransactionName)
{
    GEditor->BeginTransaction(FText::FromString(TransactionName));
}

void UMaterialMCPReaderLibrary::EndMaterialTransaction()
{
    GEditor->EndTransaction();
}

// ============================================================================
// Task 6: BuildMaterialGraph
// ============================================================================

/** Map string property name to EMaterialProperty. */
static EMaterialProperty ParseMaterialProperty(const FString& PropName)
{
    static const TMap<FString, EMaterialProperty> Map = {
        { TEXT("BaseColor"),            MP_BaseColor },
        { TEXT("Metallic"),             MP_Metallic },
        { TEXT("Specular"),             MP_Specular },
        { TEXT("Roughness"),            MP_Roughness },
        { TEXT("Anisotropy"),           MP_Anisotropy },
        { TEXT("EmissiveColor"),        MP_EmissiveColor },
        { TEXT("Opacity"),              MP_Opacity },
        { TEXT("OpacityMask"),          MP_OpacityMask },
        { TEXT("Normal"),               MP_Normal },
        { TEXT("WorldPositionOffset"),  MP_WorldPositionOffset },
        { TEXT("SubsurfaceColor"),      MP_SubsurfaceColor },
        { TEXT("AmbientOcclusion"),     MP_AmbientOcclusion },
        { TEXT("Refraction"),           MP_Refraction },
        { TEXT("PixelDepthOffset"),     MP_PixelDepthOffset },
        { TEXT("ShadingModel"),         MP_ShadingModel },
    };

    const EMaterialProperty* Found = Map.Find(PropName);
    return Found ? *Found : MP_MAX;
}

/** Map string to ECustomMaterialOutputType. */
static ECustomMaterialOutputType ParseCustomOutputType(const FString& TypeName)
{
    if (TypeName == TEXT("CMOT_Float1") || TypeName == TEXT("Float1")) return CMOT_Float1;
    if (TypeName == TEXT("CMOT_Float2") || TypeName == TEXT("Float2")) return CMOT_Float2;
    if (TypeName == TEXT("CMOT_Float3") || TypeName == TEXT("Float3")) return CMOT_Float3;
    if (TypeName == TEXT("CMOT_Float4") || TypeName == TEXT("Float4")) return CMOT_Float4;
    return CMOT_Float1;
}

FString UMaterialMCPReaderLibrary::BuildMaterialGraph(const FString& AssetPath, const FString& GraphSpecJson, bool bClearExisting)
{
    // --- Load material ---
    UMaterial* Mat = LoadBaseMaterial(AssetPath);
    if (!Mat)
    {
        return MakeErrorJson(FString::Printf(TEXT("Failed to load base material at '%s'"), *AssetPath));
    }

    // --- Parse JSON spec ---
    TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(GraphSpecJson);
    TSharedPtr<FJsonObject> Spec;
    if (!FJsonSerializer::Deserialize(Reader, Spec) || !Spec.IsValid())
    {
        return MakeErrorJson(TEXT("Failed to parse GraphSpecJson"));
    }

    TArray<TSharedPtr<FJsonValue>> ErrorsArray;
    int32 NodesCreated = 0;
    int32 ConnectionsMade = 0;

    // --- Begin undo transaction ---
    GEditor->BeginTransaction(FText::FromString(TEXT("BuildMaterialGraph")));
    Mat->Modify();

    // --- Clear existing expressions if requested ---
    if (bClearExisting)
    {
        UMaterialEditingLibrary::DeleteAllMaterialExpressions(Mat);
    }

    // Id → expression mapping
    TMap<FString, UMaterialExpression*> IdToExpr;

    // =======================================================================
    // Phase 1 — Create standard nodes
    // =======================================================================
    const TArray<TSharedPtr<FJsonValue>>* NodesArray = nullptr;
    if (Spec->TryGetArrayField(TEXT("nodes"), NodesArray))
    {
        for (const TSharedPtr<FJsonValue>& NodeVal : *NodesArray)
        {
            const TSharedPtr<FJsonObject>* NodeObjPtr = nullptr;
            if (!NodeVal || !NodeVal->TryGetObject(NodeObjPtr) || !NodeObjPtr)
            {
                continue;
            }
            const TSharedPtr<FJsonObject>& NodeObj = *NodeObjPtr;

            FString Id = NodeObj->GetStringField(TEXT("id"));
            FString ShortClass = NodeObj->GetStringField(TEXT("class"));

            // Resolve short name → full class name
            FString FullClassName = ShortClass;
            if (!ShortClass.StartsWith(TEXT("MaterialExpression")))
            {
                FullClassName = FString::Printf(TEXT("MaterialExpression%s"), *ShortClass);
            }

            UClass* ExprClass = FindObject<UClass>(static_cast<UObject*>(nullptr), *FullClassName);
            if (!ExprClass)
            {
                auto ErrJson = MakeShared<FJsonObject>();
                ErrJson->SetStringField(TEXT("node_id"), Id);
                ErrJson->SetStringField(TEXT("error"), FString::Printf(TEXT("Class '%s' not found"), *FullClassName));
                ErrorsArray.Add(MakeShared<FJsonValueObject>(ErrJson));
                continue;
            }

            // Position
            int32 PosX = 0, PosY = 0;
            const TArray<TSharedPtr<FJsonValue>>* PosArray = nullptr;
            if (NodeObj->TryGetArrayField(TEXT("pos"), PosArray) && PosArray->Num() >= 2)
            {
                PosX = static_cast<int32>((*PosArray)[0]->AsNumber());
                PosY = static_cast<int32>((*PosArray)[1]->AsNumber());
            }

            UMaterialExpression* NewExpr = UMaterialEditingLibrary::CreateMaterialExpression(
                Mat, ExprClass, PosX, PosY);

            if (!NewExpr)
            {
                auto ErrJson = MakeShared<FJsonObject>();
                ErrJson->SetStringField(TEXT("node_id"), Id);
                ErrJson->SetStringField(TEXT("error"), FString::Printf(TEXT("Failed to create expression of class '%s'"), *FullClassName));
                ErrorsArray.Add(MakeShared<FJsonValueObject>(ErrJson));
                continue;
            }

            // Set properties
            const TSharedPtr<FJsonObject>* PropsObjPtr = nullptr;
            if (NodeObj->TryGetObjectField(TEXT("props"), PropsObjPtr) && PropsObjPtr)
            {
                const TSharedPtr<FJsonObject>& PropsObj = *PropsObjPtr;
                for (const auto& Pair : PropsObj->Values)
                {
                    FProperty* Prop = NewExpr->GetClass()->FindPropertyByName(*Pair.Key);
                    if (!Prop)
                    {
                        auto ErrJson = MakeShared<FJsonObject>();
                        ErrJson->SetStringField(TEXT("node_id"), Id);
                        ErrJson->SetStringField(TEXT("warning"), FString::Printf(TEXT("Property '%s' not found on '%s'"), *Pair.Key, *FullClassName));
                        ErrorsArray.Add(MakeShared<FJsonValueObject>(ErrJson));
                        continue;
                    }

                    FString ValueStr = Pair.Value->AsString();
                    void* ValuePtr = Prop->ContainerPtrToValuePtr<void>(NewExpr);

                    // Try numeric types first for precision, fall back to ImportText
                    if (FFloatProperty* FloatProp = CastField<FFloatProperty>(Prop))
                    {
                        FloatProp->SetPropertyValue(ValuePtr, static_cast<float>(Pair.Value->AsNumber()));
                    }
                    else if (FDoubleProperty* DoubleProp = CastField<FDoubleProperty>(Prop))
                    {
                        DoubleProp->SetPropertyValue(ValuePtr, Pair.Value->AsNumber());
                    }
                    else if (FIntProperty* IntProp = CastField<FIntProperty>(Prop))
                    {
                        IntProp->SetPropertyValue(ValuePtr, static_cast<int32>(Pair.Value->AsNumber()));
                    }
                    else if (FBoolProperty* BoolProp = CastField<FBoolProperty>(Prop))
                    {
                        BoolProp->SetPropertyValue(ValuePtr, Pair.Value->AsBool());
                    }
                    else
                    {
                        Prop->ImportText_Direct(*ValueStr, ValuePtr, NewExpr, PPF_None);
                    }
                }
            }

            IdToExpr.Add(Id, NewExpr);
            NodesCreated++;
        }
    }

    // =======================================================================
    // Phase 2 — Create custom HLSL nodes
    // =======================================================================
    const TArray<TSharedPtr<FJsonValue>>* CustomArray = nullptr;
    if (Spec->TryGetArrayField(TEXT("custom_hlsl_nodes"), CustomArray))
    {
        for (const TSharedPtr<FJsonValue>& CustomVal : *CustomArray)
        {
            const TSharedPtr<FJsonObject>* CustomObjPtr = nullptr;
            if (!CustomVal || !CustomVal->TryGetObject(CustomObjPtr) || !CustomObjPtr)
            {
                continue;
            }
            const TSharedPtr<FJsonObject>& CustomObj = *CustomObjPtr;

            FString Id = CustomObj->GetStringField(TEXT("id"));

            // Position
            int32 PosX = 0, PosY = 0;
            const TArray<TSharedPtr<FJsonValue>>* PosArray = nullptr;
            if (CustomObj->TryGetArrayField(TEXT("pos"), PosArray) && PosArray->Num() >= 2)
            {
                PosX = static_cast<int32>((*PosArray)[0]->AsNumber());
                PosY = static_cast<int32>((*PosArray)[1]->AsNumber());
            }

            UMaterialExpression* BaseExpr = UMaterialEditingLibrary::CreateMaterialExpression(
                Mat, UMaterialExpressionCustom::StaticClass(), PosX, PosY);

            UMaterialExpressionCustom* CustomExpr = Cast<UMaterialExpressionCustom>(BaseExpr);
            if (!CustomExpr)
            {
                auto ErrJson = MakeShared<FJsonObject>();
                ErrJson->SetStringField(TEXT("node_id"), Id);
                ErrJson->SetStringField(TEXT("error"), TEXT("Failed to create Custom HLSL expression"));
                ErrorsArray.Add(MakeShared<FJsonValueObject>(ErrJson));
                continue;
            }

            // Set code and description
            CustomExpr->Code = CustomObj->GetStringField(TEXT("code"));
            if (CustomObj->HasField(TEXT("description")))
            {
                CustomExpr->Description = CustomObj->GetStringField(TEXT("description"));
            }

            // Set output type
            if (CustomObj->HasField(TEXT("output_type")))
            {
                CustomExpr->OutputType = ParseCustomOutputType(CustomObj->GetStringField(TEXT("output_type")));
            }

            // Set inputs
            const TArray<TSharedPtr<FJsonValue>>* InputsArray = nullptr;
            if (CustomObj->TryGetArrayField(TEXT("inputs"), InputsArray))
            {
                CustomExpr->Inputs.Empty();
                for (const TSharedPtr<FJsonValue>& InputVal : *InputsArray)
                {
                    const TSharedPtr<FJsonObject>* InputObjPtr = nullptr;
                    if (InputVal && InputVal->TryGetObject(InputObjPtr) && InputObjPtr)
                    {
                        FCustomInput NewInput;
                        NewInput.InputName = *(*InputObjPtr)->GetStringField(TEXT("name"));
                        CustomExpr->Inputs.Add(NewInput);
                    }
                }
            }

            // Set additional outputs
            const TArray<TSharedPtr<FJsonValue>>* AddOutputsArray = nullptr;
            if (CustomObj->TryGetArrayField(TEXT("additional_outputs"), AddOutputsArray))
            {
                CustomExpr->AdditionalOutputs.Empty();
                for (const TSharedPtr<FJsonValue>& OutVal : *AddOutputsArray)
                {
                    const TSharedPtr<FJsonObject>* OutObjPtr = nullptr;
                    if (OutVal && OutVal->TryGetObject(OutObjPtr) && OutObjPtr)
                    {
                        FCustomOutput NewOutput;
                        NewOutput.OutputName = *(*OutObjPtr)->GetStringField(TEXT("name"));
                        if ((*OutObjPtr)->HasField(TEXT("type")))
                        {
                            NewOutput.OutputType = ParseCustomOutputType((*OutObjPtr)->GetStringField(TEXT("type")));
                        }
                        CustomExpr->AdditionalOutputs.Add(NewOutput);
                    }
                }
            }

            // Rebuild outputs array to reflect the additional outputs we just added
            CustomExpr->RebuildOutputs();

            IdToExpr.Add(Id, CustomExpr);
            NodesCreated++;
        }
    }

    // =======================================================================
    // Phase 3 — Wire connections between expressions
    // =======================================================================
    const TArray<TSharedPtr<FJsonValue>>* ConnsArray = nullptr;
    if (Spec->TryGetArrayField(TEXT("connections"), ConnsArray))
    {
        for (const TSharedPtr<FJsonValue>& ConnVal : *ConnsArray)
        {
            const TSharedPtr<FJsonObject>* ConnObjPtr = nullptr;
            if (!ConnVal || !ConnVal->TryGetObject(ConnObjPtr) || !ConnObjPtr)
            {
                continue;
            }
            const TSharedPtr<FJsonObject>& ConnObj = *ConnObjPtr;

            FString FromId = ConnObj->GetStringField(TEXT("from"));
            FString ToId = ConnObj->GetStringField(TEXT("to"));
            FString FromPin = ConnObj->HasField(TEXT("from_pin")) ? ConnObj->GetStringField(TEXT("from_pin")) : TEXT("");
            FString ToPin = ConnObj->HasField(TEXT("to_pin")) ? ConnObj->GetStringField(TEXT("to_pin")) : TEXT("");

            UMaterialExpression** FromPtr = IdToExpr.Find(FromId);
            UMaterialExpression** ToPtr = IdToExpr.Find(ToId);

            if (!FromPtr || !*FromPtr)
            {
                auto ErrJson = MakeShared<FJsonObject>();
                ErrJson->SetStringField(TEXT("connection"), FString::Printf(TEXT("%s -> %s"), *FromId, *ToId));
                ErrJson->SetStringField(TEXT("error"), FString::Printf(TEXT("Source node '%s' not found"), *FromId));
                ErrorsArray.Add(MakeShared<FJsonValueObject>(ErrJson));
                continue;
            }
            if (!ToPtr || !*ToPtr)
            {
                auto ErrJson = MakeShared<FJsonObject>();
                ErrJson->SetStringField(TEXT("connection"), FString::Printf(TEXT("%s -> %s"), *FromId, *ToId));
                ErrJson->SetStringField(TEXT("error"), FString::Printf(TEXT("Target node '%s' not found"), *ToId));
                ErrorsArray.Add(MakeShared<FJsonValueObject>(ErrJson));
                continue;
            }

            bool bConnected = UMaterialEditingLibrary::ConnectMaterialExpressions(*FromPtr, FromPin, *ToPtr, ToPin);
            if (bConnected)
            {
                ConnectionsMade++;
            }
            else
            {
                auto ErrJson = MakeShared<FJsonObject>();
                ErrJson->SetStringField(TEXT("connection"), FString::Printf(TEXT("%s.%s -> %s.%s"), *FromId, *FromPin, *ToId, *ToPin));
                ErrJson->SetStringField(TEXT("error"), TEXT("ConnectMaterialExpressions returned false"));
                ErrorsArray.Add(MakeShared<FJsonValueObject>(ErrJson));
            }
        }
    }

    // =======================================================================
    // Phase 4 — Wire material output properties
    // =======================================================================
    const TArray<TSharedPtr<FJsonValue>>* OutputsArray = nullptr;
    if (Spec->TryGetArrayField(TEXT("outputs"), OutputsArray))
    {
        for (const TSharedPtr<FJsonValue>& OutVal : *OutputsArray)
        {
            const TSharedPtr<FJsonObject>* OutObjPtr = nullptr;
            if (!OutVal || !OutVal->TryGetObject(OutObjPtr) || !OutObjPtr)
            {
                continue;
            }
            const TSharedPtr<FJsonObject>& OutObj = *OutObjPtr;

            FString FromId = OutObj->GetStringField(TEXT("from"));
            FString FromPin = OutObj->HasField(TEXT("from_pin")) ? OutObj->GetStringField(TEXT("from_pin")) : TEXT("");
            FString ToProp = OutObj->GetStringField(TEXT("to_property"));

            UMaterialExpression** FromPtr = IdToExpr.Find(FromId);
            if (!FromPtr || !*FromPtr)
            {
                auto ErrJson = MakeShared<FJsonObject>();
                ErrJson->SetStringField(TEXT("output"), ToProp);
                ErrJson->SetStringField(TEXT("error"), FString::Printf(TEXT("Source node '%s' not found"), *FromId));
                ErrorsArray.Add(MakeShared<FJsonValueObject>(ErrJson));
                continue;
            }

            EMaterialProperty MatProp = ParseMaterialProperty(ToProp);
            if (MatProp == MP_MAX)
            {
                auto ErrJson = MakeShared<FJsonObject>();
                ErrJson->SetStringField(TEXT("output"), ToProp);
                ErrJson->SetStringField(TEXT("error"), FString::Printf(TEXT("Unknown material property '%s'"), *ToProp));
                ErrorsArray.Add(MakeShared<FJsonValueObject>(ErrJson));
                continue;
            }

            bool bConnected = UMaterialEditingLibrary::ConnectMaterialProperty(*FromPtr, FromPin, MatProp);
            if (bConnected)
            {
                ConnectionsMade++;
            }
            else
            {
                auto ErrJson = MakeShared<FJsonObject>();
                ErrJson->SetStringField(TEXT("output"), ToProp);
                ErrJson->SetStringField(TEXT("error"), TEXT("ConnectMaterialProperty returned false"));
                ErrorsArray.Add(MakeShared<FJsonValueObject>(ErrJson));
            }
        }
    }

    // --- End undo transaction ---
    GEditor->EndTransaction();

    // --- Build result JSON ---
    auto ResultJson = MakeShared<FJsonObject>();
    ResultJson->SetBoolField(TEXT("success"), ErrorsArray.Num() == 0);
    ResultJson->SetStringField(TEXT("asset_path"), AssetPath);
    ResultJson->SetNumberField(TEXT("nodes_created"), NodesCreated);
    ResultJson->SetNumberField(TEXT("connections_made"), ConnectionsMade);

    // Id → actual UObject name mapping
    auto IdMapJson = MakeShared<FJsonObject>();
    for (const auto& Pair : IdToExpr)
    {
        if (Pair.Value)
        {
            IdMapJson->SetStringField(Pair.Key, Pair.Value->GetName());
        }
    }
    ResultJson->SetObjectField(TEXT("id_to_name"), IdMapJson);

    // Convert errors to JSON values
    TArray<TSharedPtr<FJsonValue>> ErrorsJsonValues;
    for (const TSharedPtr<FJsonValue>& Err : ErrorsArray)
    {
        ErrorsJsonValues.Add(Err);
    }
    ResultJson->SetArrayField(TEXT("errors"), ErrorsJsonValues);

    FString Output;
    auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Output);
    FJsonSerializer::Serialize(ResultJson, Writer);
    return Output;
}

// ============================================================================
// Task 7: ExportMaterialGraph
// ============================================================================

/** Map ECustomMaterialOutputType to string. */
static FString CustomOutputTypeToString(ECustomMaterialOutputType Type)
{
    switch (Type)
    {
    case CMOT_Float1: return TEXT("Float1");
    case CMOT_Float2: return TEXT("Float2");
    case CMOT_Float3: return TEXT("Float3");
    case CMOT_Float4: return TEXT("Float4");
    default: return TEXT("Float1");
    }
}

/** Map EMaterialProperty to string name. */
static FString MaterialPropertyToString(EMaterialProperty Prop)
{
    switch (Prop)
    {
    case MP_BaseColor:            return TEXT("BaseColor");
    case MP_Metallic:             return TEXT("Metallic");
    case MP_Specular:             return TEXT("Specular");
    case MP_Roughness:            return TEXT("Roughness");
    case MP_Anisotropy:           return TEXT("Anisotropy");
    case MP_EmissiveColor:        return TEXT("EmissiveColor");
    case MP_Opacity:              return TEXT("Opacity");
    case MP_OpacityMask:          return TEXT("OpacityMask");
    case MP_Normal:               return TEXT("Normal");
    case MP_WorldPositionOffset:  return TEXT("WorldPositionOffset");
    case MP_SubsurfaceColor:      return TEXT("SubsurfaceColor");
    case MP_AmbientOcclusion:     return TEXT("AmbientOcclusion");
    case MP_Refraction:           return TEXT("Refraction");
    case MP_PixelDepthOffset:     return TEXT("PixelDepthOffset");
    case MP_ShadingModel:         return TEXT("ShadingModel");
    default:                      return TEXT("");
    }
}

FString UMaterialMCPReaderLibrary::ExportMaterialGraph(const FString& AssetPath)
{
    UMaterial* Mat = LoadBaseMaterial(AssetPath);
    if (!Mat)
    {
        return MakeErrorJson(FString::Printf(TEXT("Failed to load base material at '%s'"), *AssetPath));
    }

    TConstArrayView<TObjectPtr<UMaterialExpression>> Expressions = Mat->GetExpressions();

    // Build expression → ID map for connection resolution
    TMap<UMaterialExpression*, FString> ExprToId;
    for (const TObjectPtr<UMaterialExpression>& Expr : Expressions)
    {
        if (Expr)
        {
            ExprToId.Add(Expr, Expr->GetName());
        }
    }

    // Separate standard nodes from custom HLSL nodes
    TArray<TSharedPtr<FJsonValue>> NodesArray;
    TArray<TSharedPtr<FJsonValue>> CustomHlslArray;

    for (const TObjectPtr<UMaterialExpression>& Expr : Expressions)
    {
        if (!Expr)
        {
            continue;
        }

        const UMaterialExpressionCustom* CustomExpr = Cast<UMaterialExpressionCustom>(Expr);

        if (CustomExpr)
        {
            // Custom HLSL node
            auto NodeJson = MakeShared<FJsonObject>();
            NodeJson->SetStringField(TEXT("id"), Expr->GetName());

            TArray<TSharedPtr<FJsonValue>> PosArr;
            PosArr.Add(MakeShared<FJsonValueNumber>(Expr->MaterialExpressionEditorX));
            PosArr.Add(MakeShared<FJsonValueNumber>(Expr->MaterialExpressionEditorY));
            NodeJson->SetArrayField(TEXT("pos"), PosArr);

            NodeJson->SetStringField(TEXT("code"), CustomExpr->Code);
            NodeJson->SetStringField(TEXT("description"), CustomExpr->Description);
            NodeJson->SetStringField(TEXT("output_type"), CustomOutputTypeToString(CustomExpr->OutputType));

            // Inputs
            TArray<TSharedPtr<FJsonValue>> InputsArr;
            for (const FCustomInput& CustInput : CustomExpr->Inputs)
            {
                auto InputJson = MakeShared<FJsonObject>();
                InputJson->SetStringField(TEXT("name"), CustInput.InputName.ToString());
                InputsArr.Add(MakeShared<FJsonValueObject>(InputJson));
            }
            NodeJson->SetArrayField(TEXT("inputs"), InputsArr);

            // Additional outputs
            TArray<TSharedPtr<FJsonValue>> AddOutputsArr;
            for (const FCustomOutput& AddOut : CustomExpr->AdditionalOutputs)
            {
                auto OutJson = MakeShared<FJsonObject>();
                OutJson->SetStringField(TEXT("name"), AddOut.OutputName.ToString());
                OutJson->SetStringField(TEXT("type"), CustomOutputTypeToString(AddOut.OutputType));
                AddOutputsArr.Add(MakeShared<FJsonValueObject>(OutJson));
            }
            NodeJson->SetArrayField(TEXT("additional_outputs"), AddOutputsArr);

            CustomHlslArray.Add(MakeShared<FJsonValueObject>(NodeJson));
        }
        else
        {
            // Standard node
            auto NodeJson = MakeShared<FJsonObject>();
            NodeJson->SetStringField(TEXT("id"), Expr->GetName());

            // Strip "MaterialExpression" prefix for short class name
            FString ClassName = Expr->GetClass()->GetName();
            if (ClassName.StartsWith(TEXT("MaterialExpression")))
            {
                ClassName = ClassName.Mid(18); // len("MaterialExpression") == 18
            }
            NodeJson->SetStringField(TEXT("class"), ClassName);

            TArray<TSharedPtr<FJsonValue>> PosArr;
            PosArr.Add(MakeShared<FJsonValueNumber>(Expr->MaterialExpressionEditorX));
            PosArr.Add(MakeShared<FJsonValueNumber>(Expr->MaterialExpressionEditorY));
            NodeJson->SetArrayField(TEXT("pos"), PosArr);

            // Serialize all UProperties via reflection (skip base class props)
            auto PropsJson = MakeShared<FJsonObject>();
            for (TFieldIterator<FProperty> PropIt(Expr->GetClass()); PropIt; ++PropIt)
            {
                FProperty* Prop = *PropIt;
                if (!Prop || Prop->HasAnyPropertyFlags(CPF_Transient | CPF_DuplicateTransient))
                {
                    continue;
                }
                if (Prop->GetOwnerClass() == UMaterialExpression::StaticClass())
                {
                    continue;
                }
                FString ValueStr;
                const void* ValuePtr = Prop->ContainerPtrToValuePtr<void>(Expr);
                Prop->ExportTextItem_Direct(ValueStr, ValuePtr, nullptr, nullptr, PPF_None);
                if (!ValueStr.IsEmpty())
                {
                    PropsJson->SetStringField(Prop->GetName(), ValueStr);
                }
            }
            NodeJson->SetObjectField(TEXT("props"), PropsJson);

            NodesArray.Add(MakeShared<FJsonValueObject>(NodeJson));
        }
    }

    // Build connections array by iterating all expression inputs
    TArray<TSharedPtr<FJsonValue>> ConnectionsArray;
    for (const TObjectPtr<UMaterialExpression>& Expr : Expressions)
    {
        if (!Expr)
        {
            continue;
        }

        for (int32 i = 0; ; ++i)
        {
            FExpressionInput* ExprInput = Expr->GetInput(i);
            if (!ExprInput)
            {
                break;
            }
            if (!ExprInput->Expression)
            {
                continue;
            }

            auto ConnJson = MakeShared<FJsonObject>();

            FString* FromId = ExprToId.Find(ExprInput->Expression);
            ConnJson->SetStringField(TEXT("from"), FromId ? *FromId : ExprInput->Expression->GetName());

            // Get the output pin name from the source expression
            FString FromPin;
            const TArray<FExpressionOutput>& SourceOutputs = ExprInput->Expression->Outputs;
            if (SourceOutputs.IsValidIndex(ExprInput->OutputIndex))
            {
                FromPin = SourceOutputs[ExprInput->OutputIndex].OutputName.ToString();
            }
            ConnJson->SetStringField(TEXT("from_pin"), FromPin);

            ConnJson->SetStringField(TEXT("to"), Expr->GetName());
            ConnJson->SetStringField(TEXT("to_pin"), Expr->GetInputName(i).ToString());

            ConnectionsArray.Add(MakeShared<FJsonValueObject>(ConnJson));
        }
    }

    // Build outputs array for material property connections
    TArray<TSharedPtr<FJsonValue>> OutputsArray;

    static const EMaterialProperty AllMaterialProperties[] =
    {
        MP_BaseColor, MP_Metallic, MP_Specular, MP_Roughness, MP_Anisotropy,
        MP_EmissiveColor, MP_Opacity, MP_OpacityMask, MP_Normal,
        MP_WorldPositionOffset, MP_SubsurfaceColor, MP_AmbientOcclusion,
        MP_Refraction, MP_PixelDepthOffset, MP_ShadingModel,
    };

    for (EMaterialProperty MatProp : AllMaterialProperties)
    {
        FExpressionInput* PropInput = Mat->GetExpressionInputForProperty(MatProp);
        if (PropInput && PropInput->Expression)
        {
            auto OutJson = MakeShared<FJsonObject>();
            FString* FromId = ExprToId.Find(PropInput->Expression);
            OutJson->SetStringField(TEXT("from"), FromId ? *FromId : PropInput->Expression->GetName());

            FString FromPin;
            const TArray<FExpressionOutput>& SourceOutputs = PropInput->Expression->Outputs;
            if (SourceOutputs.IsValidIndex(PropInput->OutputIndex))
            {
                FromPin = SourceOutputs[PropInput->OutputIndex].OutputName.ToString();
            }
            OutJson->SetStringField(TEXT("from_pin"), FromPin);

            OutJson->SetStringField(TEXT("to_property"), MaterialPropertyToString(MatProp));
            OutputsArray.Add(MakeShared<FJsonValueObject>(OutJson));
        }
    }

    // Assemble final JSON
    auto ExportResult = MakeShared<FJsonObject>();
    ExportResult->SetBoolField(TEXT("success"), true);
    ExportResult->SetStringField(TEXT("asset_path"), AssetPath);
    ExportResult->SetArrayField(TEXT("nodes"), NodesArray);
    ExportResult->SetArrayField(TEXT("custom_hlsl_nodes"), CustomHlslArray);
    ExportResult->SetArrayField(TEXT("connections"), ConnectionsArray);
    ExportResult->SetArrayField(TEXT("outputs"), OutputsArray);

    FString ExportOutput;
    auto ExportWriter = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&ExportOutput);
    FJsonSerializer::Serialize(ExportResult, ExportWriter);
    return ExportOutput;
}

// ============================================================================
// Task 7: ImportMaterialGraph
// ============================================================================

FString UMaterialMCPReaderLibrary::ImportMaterialGraph(const FString& AssetPath, const FString& GraphJson, const FString& Mode)
{
    UMaterial* Mat = LoadBaseMaterial(AssetPath);
    if (!Mat)
    {
        return MakeErrorJson(FString::Printf(TEXT("Failed to load base material at '%s'"), *AssetPath));
    }

    if (Mode == TEXT("overwrite"))
    {
        return BuildMaterialGraph(AssetPath, GraphJson, /*bClearExisting=*/ true);
    }
    else if (Mode == TEXT("merge"))
    {
        // Parse the JSON, offset all node positions by +500 on X axis, then call BuildMaterialGraph
        TSharedRef<TJsonReader<>> JsonReader = TJsonReaderFactory<>::Create(GraphJson);
        TSharedPtr<FJsonObject> Spec;
        if (!FJsonSerializer::Deserialize(JsonReader, Spec) || !Spec.IsValid())
        {
            return MakeErrorJson(TEXT("Failed to parse GraphJson for merge"));
        }

        // Helper lambda to offset positions in a node array
        auto OffsetNodePositions = [](const TArray<TSharedPtr<FJsonValue>>* ArrayPtr)
        {
            if (!ArrayPtr) return;
            for (const TSharedPtr<FJsonValue>& NodeVal : *ArrayPtr)
            {
                const TSharedPtr<FJsonObject>* NodeObjPtr = nullptr;
                if (NodeVal && NodeVal->TryGetObject(NodeObjPtr) && NodeObjPtr)
                {
                    const TArray<TSharedPtr<FJsonValue>>* PosArray = nullptr;
                    if ((*NodeObjPtr)->TryGetArrayField(TEXT("pos"), PosArray) && PosArray->Num() >= 2)
                    {
                        double OrigX = (*PosArray)[0]->AsNumber();
                        double OrigY = (*PosArray)[1]->AsNumber();
                        TArray<TSharedPtr<FJsonValue>> NewPos;
                        NewPos.Add(MakeShared<FJsonValueNumber>(OrigX + 500.0));
                        NewPos.Add(MakeShared<FJsonValueNumber>(OrigY));
                        (*NodeObjPtr)->SetArrayField(TEXT("pos"), NewPos);
                    }
                }
            }
        };

        const TArray<TSharedPtr<FJsonValue>>* NodesArray = nullptr;
        Spec->TryGetArrayField(TEXT("nodes"), NodesArray);
        OffsetNodePositions(NodesArray);

        const TArray<TSharedPtr<FJsonValue>>* CustomArray = nullptr;
        Spec->TryGetArrayField(TEXT("custom_hlsl_nodes"), CustomArray);
        OffsetNodePositions(CustomArray);

        // Serialize the modified JSON back and call BuildMaterialGraph
        FString ModifiedJson;
        auto MergeWriter = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&ModifiedJson);
        FJsonSerializer::Serialize(Spec, MergeWriter);

        return BuildMaterialGraph(AssetPath, ModifiedJson, /*bClearExisting=*/ false);
    }
    else
    {
        return MakeErrorJson(FString::Printf(TEXT("Unknown import mode '%s'. Use 'overwrite' or 'merge'."), *Mode));
    }
}

// ============================================================================
// Task 8: ValidateMaterial
// ============================================================================

FString UMaterialMCPReaderLibrary::ValidateMaterial(const FString& AssetPath, bool bFixIssues)
{
    UMaterial* Mat = LoadBaseMaterial(AssetPath);
    if (!Mat)
    {
        return MakeErrorJson(FString::Printf(TEXT("Failed to load base material at '%s'"), *AssetPath));
    }

    TConstArrayView<TObjectPtr<UMaterialExpression>> Expressions = Mat->GetExpressions();
    TArray<TSharedPtr<FJsonValue>> IssuesArray;
    int32 FixedCount = 0;

    // -----------------------------------------------------------------------
    // Step 1: BFS from material outputs to find reachable expressions
    // -----------------------------------------------------------------------
    TSet<UMaterialExpression*> ReachableSet;
    TArray<UMaterialExpression*> BfsQueue;

    // Seed BFS from all material property connections
    static const EMaterialProperty ValidationProps[] =
    {
        MP_BaseColor, MP_Metallic, MP_Specular, MP_Roughness, MP_Anisotropy,
        MP_EmissiveColor, MP_Opacity, MP_OpacityMask, MP_Normal,
        MP_WorldPositionOffset, MP_SubsurfaceColor, MP_AmbientOcclusion,
        MP_Refraction, MP_PixelDepthOffset, MP_ShadingModel,
    };

    for (EMaterialProperty Prop : ValidationProps)
    {
        FExpressionInput* PropInput = Mat->GetExpressionInputForProperty(Prop);
        if (PropInput && PropInput->Expression)
        {
            if (!ReachableSet.Contains(PropInput->Expression))
            {
                ReachableSet.Add(PropInput->Expression);
                BfsQueue.Add(PropInput->Expression);
            }
        }
    }

    // BFS traversal — follow all inputs of reachable nodes
    while (BfsQueue.Num() > 0)
    {
        UMaterialExpression* Current = BfsQueue.Pop(EAllowShrinking::No);

        for (int32 i = 0; ; ++i)
        {
            FExpressionInput* NodeInput = Current->GetInput(i);
            if (!NodeInput)
            {
                break;
            }
            if (NodeInput->Expression && !ReachableSet.Contains(NodeInput->Expression))
            {
                ReachableSet.Add(NodeInput->Expression);
                BfsQueue.Add(NodeInput->Expression);
            }
        }
    }

    // -----------------------------------------------------------------------
    // Step 2: Check for issues
    // -----------------------------------------------------------------------

    // Track parameter names for duplicate detection
    TMap<FString, TArray<UMaterialExpression*>> ParameterNames;

    // Collect expressions to delete (islands) if fixing
    TArray<UMaterialExpression*> IslandExprs;

    for (const TObjectPtr<UMaterialExpression>& Expr : Expressions)
    {
        if (!Expr)
        {
            continue;
        }

        bool bIsReachable = ReachableSet.Contains(Expr);

        // Check 1: Disconnected islands (skip comments)
        if (!bIsReachable && !Cast<UMaterialExpressionComment>(Expr))
        {
            auto IssueJson = MakeShared<FJsonObject>();
            IssueJson->SetStringField(TEXT("severity"), TEXT("warning"));
            IssueJson->SetStringField(TEXT("type"), TEXT("island"));
            IssueJson->SetStringField(TEXT("expression"), Expr->GetName());
            IssueJson->SetStringField(TEXT("class"), Expr->GetClass()->GetName());

            bool bFixed = false;
            if (bFixIssues)
            {
                IslandExprs.Add(Expr);
                bFixed = true;
                FixedCount++;
            }
            IssueJson->SetBoolField(TEXT("fixed"), bFixed);
            IssuesArray.Add(MakeShared<FJsonValueObject>(IssueJson));
        }

        // Check 2: Broken texture refs
        if (const auto* TexBase = Cast<UMaterialExpressionTextureBase>(Expr))
        {
            if (!TexBase->Texture)
            {
                auto IssueJson = MakeShared<FJsonObject>();
                IssueJson->SetStringField(TEXT("severity"), TEXT("error"));
                IssueJson->SetStringField(TEXT("type"), TEXT("broken_texture_ref"));
                IssueJson->SetStringField(TEXT("expression"), Expr->GetName());
                IssueJson->SetBoolField(TEXT("fixed"), false);
                IssuesArray.Add(MakeShared<FJsonValueObject>(IssueJson));
            }
        }

        // Check 4: Missing material functions
        if (const auto* FuncCall = Cast<UMaterialExpressionMaterialFunctionCall>(Expr))
        {
            if (!FuncCall->MaterialFunction)
            {
                auto IssueJson = MakeShared<FJsonObject>();
                IssueJson->SetStringField(TEXT("severity"), TEXT("error"));
                IssueJson->SetStringField(TEXT("type"), TEXT("missing_material_function"));
                IssueJson->SetStringField(TEXT("expression"), Expr->GetName());
                IssueJson->SetBoolField(TEXT("fixed"), false);
                IssuesArray.Add(MakeShared<FJsonValueObject>(IssueJson));
            }
        }

        // Collect parameter names for duplicate detection
        if (const auto* Param = Cast<UMaterialExpressionParameter>(Expr))
        {
            ParameterNames.FindOrAdd(Param->ParameterName.ToString()).Add(Expr);
        }
        else if (const auto* TexParam = Cast<UMaterialExpressionTextureSampleParameter>(Expr))
        {
            ParameterNames.FindOrAdd(TexParam->ParameterName.ToString()).Add(Expr);
        }

        // Check 5: Unused parameters (parameter node not reachable)
        if (!bIsReachable)
        {
            bool bIsParam = Cast<UMaterialExpressionParameter>(Expr) != nullptr
                || Cast<UMaterialExpressionTextureSampleParameter>(Expr) != nullptr;
            if (bIsParam)
            {
                auto IssueJson = MakeShared<FJsonObject>();
                IssueJson->SetStringField(TEXT("severity"), TEXT("warning"));
                IssueJson->SetStringField(TEXT("type"), TEXT("unused_parameter"));
                IssueJson->SetStringField(TEXT("expression"), Expr->GetName());
                IssueJson->SetBoolField(TEXT("fixed"), false);
                IssuesArray.Add(MakeShared<FJsonValueObject>(IssueJson));
            }
        }
    }

    // Check 3: Duplicate parameter names
    for (const auto& Pair : ParameterNames)
    {
        if (Pair.Value.Num() > 1)
        {
            auto IssueJson = MakeShared<FJsonObject>();
            IssueJson->SetStringField(TEXT("severity"), TEXT("warning"));
            IssueJson->SetStringField(TEXT("type"), TEXT("duplicate_parameter_name"));
            IssueJson->SetStringField(TEXT("parameter_name"), Pair.Key);
            IssueJson->SetNumberField(TEXT("count"), Pair.Value.Num());

            TArray<TSharedPtr<FJsonValue>> DupExprs;
            for (UMaterialExpression* DupExpr : Pair.Value)
            {
                DupExprs.Add(MakeShared<FJsonValueString>(DupExpr->GetName()));
            }
            IssueJson->SetArrayField(TEXT("expressions"), DupExprs);
            IssueJson->SetBoolField(TEXT("fixed"), false);
            IssuesArray.Add(MakeShared<FJsonValueObject>(IssueJson));
        }
    }

    // Check 6: Expression count warning
    if (Expressions.Num() > 200)
    {
        auto IssueJson = MakeShared<FJsonObject>();
        IssueJson->SetStringField(TEXT("severity"), TEXT("info"));
        IssueJson->SetStringField(TEXT("type"), TEXT("high_expression_count"));
        IssueJson->SetNumberField(TEXT("count"), Expressions.Num());
        IssueJson->SetBoolField(TEXT("fixed"), false);
        IssuesArray.Add(MakeShared<FJsonValueObject>(IssueJson));
    }

    // -----------------------------------------------------------------------
    // Step 3: Apply fixes — delete island expressions
    // -----------------------------------------------------------------------
    if (bFixIssues && IslandExprs.Num() > 0)
    {
        GEditor->BeginTransaction(FText::FromString(TEXT("ValidateMaterial_FixIslands")));
        Mat->Modify();
        for (UMaterialExpression* IslandExpr : IslandExprs)
        {
            UMaterialEditingLibrary::DeleteMaterialExpression(Mat, IslandExpr);
        }
        GEditor->EndTransaction();
    }

    // -----------------------------------------------------------------------
    // Build result JSON
    // -----------------------------------------------------------------------
    auto ValidateResult = MakeShared<FJsonObject>();
    ValidateResult->SetBoolField(TEXT("success"), true);
    ValidateResult->SetStringField(TEXT("asset_path"), AssetPath);
    ValidateResult->SetArrayField(TEXT("issues"), IssuesArray);
    ValidateResult->SetNumberField(TEXT("issue_count"), IssuesArray.Num());
    ValidateResult->SetNumberField(TEXT("fixed_count"), FixedCount);

    FString ValidateOutput;
    auto ValidateWriter = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&ValidateOutput);
    FJsonSerializer::Serialize(ValidateResult, ValidateWriter);
    return ValidateOutput;
}

// ============================================================================
// Task 9: RenderMaterialPreview
// ============================================================================

FString UMaterialMCPReaderLibrary::RenderMaterialPreview(const FString& AssetPath, int32 Resolution)
{
    if (Resolution <= 0)
    {
        Resolution = 256;
    }

    UObject* LoadedAsset = UEditorAssetLibrary::LoadAsset(AssetPath);
    if (!LoadedAsset)
    {
        return MakeErrorJson(FString::Printf(TEXT("Failed to load asset at '%s'"), *AssetPath));
    }

    // Use the thumbnail manager to render a thumbnail
    FObjectThumbnail Thumbnail;

    ThumbnailTools::RenderThumbnail(LoadedAsset, Resolution, Resolution,
        ThumbnailTools::EThumbnailTextureFlushMode::NeverFlush, nullptr, &Thumbnail);

    if (Thumbnail.GetImageWidth() == 0 || Thumbnail.GetImageHeight() == 0)
    {
        return MakeErrorJson(TEXT("Thumbnail rendering produced an empty image"));
    }

    // Convert BGRA8 thumbnail data to PNG
    TArray<uint8>& ThumbData = Thumbnail.AccessImageData();
    int32 Width = Thumbnail.GetImageWidth();
    int32 Height = Thumbnail.GetImageHeight();

    TArray64<uint8> PngData;
    FImageView ImageView((void*)ThumbData.GetData(), Width, Height, ERawImageFormat::BGRA8);
    FImageUtils::CompressImage(PngData, TEXT(".png"), ImageView);

    if (PngData.Num() == 0)
    {
        return MakeErrorJson(TEXT("Failed to compress thumbnail to PNG"));
    }

    // Save to file
    FString MaterialName = FPaths::GetBaseFilename(AssetPath);
    FString PreviewDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MaterialMCP"), TEXT("previews"));
    IFileManager::Get().MakeDirectory(*PreviewDir, true);
    FString FilePath = FPaths::Combine(PreviewDir, FString::Printf(TEXT("%s_%d.png"), *MaterialName, Resolution));

    if (!FFileHelper::SaveArrayToFile(PngData, *FilePath))
    {
        return MakeErrorJson(FString::Printf(TEXT("Failed to save PNG to '%s'"), *FilePath));
    }

    auto PreviewResult = MakeShared<FJsonObject>();
    PreviewResult->SetBoolField(TEXT("success"), true);
    PreviewResult->SetStringField(TEXT("asset_path"), AssetPath);
    PreviewResult->SetStringField(TEXT("file_path"), FilePath);
    PreviewResult->SetNumberField(TEXT("width"), Width);
    PreviewResult->SetNumberField(TEXT("height"), Height);

    FString PreviewOutput;
    auto PreviewWriter = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&PreviewOutput);
    FJsonSerializer::Serialize(PreviewResult, PreviewWriter);
    return PreviewOutput;
}

// ============================================================================
// Task 9: GetMaterialThumbnail
// ============================================================================

FString UMaterialMCPReaderLibrary::GetMaterialThumbnail(const FString& AssetPath, int32 Resolution)
{
    if (Resolution <= 0)
    {
        Resolution = 256;
    }

    UObject* LoadedAsset = UEditorAssetLibrary::LoadAsset(AssetPath);
    if (!LoadedAsset)
    {
        return MakeErrorJson(FString::Printf(TEXT("Failed to load asset at '%s'"), *AssetPath));
    }

    FObjectThumbnail Thumbnail;

    ThumbnailTools::RenderThumbnail(LoadedAsset, Resolution, Resolution,
        ThumbnailTools::EThumbnailTextureFlushMode::NeverFlush, nullptr, &Thumbnail);

    if (Thumbnail.GetImageWidth() == 0 || Thumbnail.GetImageHeight() == 0)
    {
        return MakeErrorJson(TEXT("Thumbnail rendering produced an empty image"));
    }

    // Convert BGRA8 thumbnail data to PNG
    TArray<uint8>& ThumbData = Thumbnail.AccessImageData();
    int32 Width = Thumbnail.GetImageWidth();
    int32 Height = Thumbnail.GetImageHeight();

    TArray64<uint8> PngData;
    FImageView ImageView((void*)ThumbData.GetData(), Width, Height, ERawImageFormat::BGRA8);
    FImageUtils::CompressImage(PngData, TEXT(".png"), ImageView);

    if (PngData.Num() == 0)
    {
        return MakeErrorJson(TEXT("Failed to compress thumbnail to PNG"));
    }

    // Encode as base64
    FString Base64String = FBase64::Encode(PngData.GetData(), static_cast<uint32>(PngData.Num()));

    auto ThumbResult = MakeShared<FJsonObject>();
    ThumbResult->SetBoolField(TEXT("success"), true);
    ThumbResult->SetStringField(TEXT("asset_path"), AssetPath);
    ThumbResult->SetNumberField(TEXT("width"), Width);
    ThumbResult->SetNumberField(TEXT("height"), Height);
    ThumbResult->SetStringField(TEXT("format"), TEXT("png"));
    ThumbResult->SetStringField(TEXT("encoding"), TEXT("base64"));
    ThumbResult->SetStringField(TEXT("data"), Base64String);

    FString ThumbOutput;
    auto ThumbWriter = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&ThumbOutput);
    FJsonSerializer::Serialize(ThumbResult, ThumbWriter);
    return ThumbOutput;
}

// ============================================================================
// Task 10: CreateCustomHLSLNode
// ============================================================================

FString UMaterialMCPReaderLibrary::CreateCustomHLSLNode(const FString& AssetPath, const FString& Code,
    const FString& Description, const FString& OutputType,
    const FString& InputsJson, const FString& AdditionalOutputsJson,
    int32 PosX, int32 PosY)
{
    UMaterial* Mat = LoadBaseMaterial(AssetPath);
    if (!Mat)
    {
        return MakeErrorJson(FString::Printf(TEXT("Failed to load base material at '%s'"), *AssetPath));
    }

    GEditor->BeginTransaction(FText::FromString(TEXT("CreateCustomHLSLNode")));
    Mat->Modify();

    UMaterialExpression* BaseExpr = UMaterialEditingLibrary::CreateMaterialExpression(
        Mat, UMaterialExpressionCustom::StaticClass(), PosX, PosY);

    UMaterialExpressionCustom* CustomExpr = Cast<UMaterialExpressionCustom>(BaseExpr);
    if (!CustomExpr)
    {
        GEditor->EndTransaction();
        return MakeErrorJson(TEXT("Failed to create Custom HLSL expression"));
    }

    // Set code and description
    CustomExpr->Code = Code;
    CustomExpr->Description = Description;

    // Set output type
    if (!OutputType.IsEmpty())
    {
        CustomExpr->OutputType = ParseCustomOutputType(OutputType);
    }

    // Set inputs from JSON
    if (!InputsJson.IsEmpty())
    {
        TSharedRef<TJsonReader<>> InputsReader = TJsonReaderFactory<>::Create(InputsJson);
        TArray<TSharedPtr<FJsonValue>> ParsedInputs;
        if (FJsonSerializer::Deserialize(InputsReader, ParsedInputs))
        {
            CustomExpr->Inputs.Empty();
            for (const TSharedPtr<FJsonValue>& InputVal : ParsedInputs)
            {
                const TSharedPtr<FJsonObject>* InputObjPtr = nullptr;
                if (InputVal && InputVal->TryGetObject(InputObjPtr) && InputObjPtr)
                {
                    FCustomInput NewInput;
                    NewInput.InputName = *(*InputObjPtr)->GetStringField(TEXT("name"));
                    CustomExpr->Inputs.Add(NewInput);
                }
            }
        }
    }

    // Set additional outputs from JSON
    if (!AdditionalOutputsJson.IsEmpty())
    {
        TSharedRef<TJsonReader<>> OutputsReader = TJsonReaderFactory<>::Create(AdditionalOutputsJson);
        TArray<TSharedPtr<FJsonValue>> ParsedOutputs;
        if (FJsonSerializer::Deserialize(OutputsReader, ParsedOutputs))
        {
            CustomExpr->AdditionalOutputs.Empty();
            for (const TSharedPtr<FJsonValue>& OutVal : ParsedOutputs)
            {
                const TSharedPtr<FJsonObject>* OutObjPtr = nullptr;
                if (OutVal && OutVal->TryGetObject(OutObjPtr) && OutObjPtr)
                {
                    FCustomOutput NewOutput;
                    NewOutput.OutputName = *(*OutObjPtr)->GetStringField(TEXT("name"));
                    if ((*OutObjPtr)->HasField(TEXT("type")))
                    {
                        NewOutput.OutputType = ParseCustomOutputType((*OutObjPtr)->GetStringField(TEXT("type")));
                    }
                    CustomExpr->AdditionalOutputs.Add(NewOutput);
                }
            }
        }
    }

    // Rebuild outputs to reflect the additional outputs
    CustomExpr->RebuildOutputs();

    GEditor->EndTransaction();

    // Build result JSON
    auto HlslResult = MakeShared<FJsonObject>();
    HlslResult->SetBoolField(TEXT("success"), true);
    HlslResult->SetStringField(TEXT("asset_path"), AssetPath);
    HlslResult->SetStringField(TEXT("expression_name"), CustomExpr->GetName());
    HlslResult->SetStringField(TEXT("description"), CustomExpr->Description);
    HlslResult->SetStringField(TEXT("output_type"), CustomOutputTypeToString(CustomExpr->OutputType));
    HlslResult->SetNumberField(TEXT("input_count"), CustomExpr->Inputs.Num());
    HlslResult->SetNumberField(TEXT("additional_output_count"), CustomExpr->AdditionalOutputs.Num());
    HlslResult->SetNumberField(TEXT("pos_x"), PosX);
    HlslResult->SetNumberField(TEXT("pos_y"), PosY);

    FString HlslOutput;
    auto HlslWriter = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&HlslOutput);
    FJsonSerializer::Serialize(HlslResult, HlslWriter);
    return HlslOutput;
}

// ============================================================================
// Task 10: GetMaterialLayerInfo
// ============================================================================

FString UMaterialMCPReaderLibrary::GetMaterialLayerInfo(const FString& AssetPath)
{
    UObject* LoadedAsset = UEditorAssetLibrary::LoadAsset(AssetPath);
    if (!LoadedAsset)
    {
        return MakeErrorJson(FString::Printf(TEXT("Failed to load asset at '%s'"), *AssetPath));
    }

    auto LayerResult = MakeShared<FJsonObject>();
    LayerResult->SetBoolField(TEXT("success"), true);
    LayerResult->SetStringField(TEXT("asset_path"), AssetPath);

    // Determine asset type
    UMaterialFunctionMaterialLayer* Layer = Cast<UMaterialFunctionMaterialLayer>(LoadedAsset);
    UMaterialFunctionMaterialLayerBlend* LayerBlend = Cast<UMaterialFunctionMaterialLayerBlend>(LoadedAsset);
    UMaterialFunction* MatFunc = Cast<UMaterialFunction>(LoadedAsset);

    if (Layer)
    {
        LayerResult->SetStringField(TEXT("type"), TEXT("MaterialLayer"));
        MatFunc = Layer; // UMaterialFunctionMaterialLayer IS-A UMaterialFunction
    }
    else if (LayerBlend)
    {
        LayerResult->SetStringField(TEXT("type"), TEXT("MaterialLayerBlend"));
        MatFunc = LayerBlend;
    }
    else if (MatFunc)
    {
        LayerResult->SetStringField(TEXT("type"), TEXT("MaterialFunction"));
    }
    else
    {
        return MakeErrorJson(FString::Printf(TEXT("Asset '%s' is not a MaterialFunction, MaterialLayer, or MaterialLayerBlend"), *AssetPath));
    }

    LayerResult->SetStringField(TEXT("description"), MatFunc->Description);

    // Get all expressions in the function
    TArray<TSharedPtr<FJsonValue>> FuncExpressionsArray;
    TArray<TSharedPtr<FJsonValue>> FuncInputsArray;
    TArray<TSharedPtr<FJsonValue>> FuncOutputsArray;

    TConstArrayView<TObjectPtr<UMaterialExpression>> FuncExprs = MatFunc->GetExpressions();

    for (const TObjectPtr<UMaterialExpression>& Expr : FuncExprs)
    {
        if (!Expr)
        {
            continue;
        }

        // Check for function inputs
        if (const auto* FuncInput = Cast<UMaterialExpressionFunctionInput>(Expr))
        {
            auto InputJson = MakeShared<FJsonObject>();
            InputJson->SetStringField(TEXT("name"), FuncInput->InputName.ToString());
            InputJson->SetStringField(TEXT("expression_name"), FuncInput->GetName());
            InputJson->SetNumberField(TEXT("sort_priority"), FuncInput->SortPriority);
            FuncInputsArray.Add(MakeShared<FJsonValueObject>(InputJson));
        }

        // Check for function outputs
        if (const auto* FuncOutput = Cast<UMaterialExpressionFunctionOutput>(Expr))
        {
            auto OutputJson = MakeShared<FJsonObject>();
            OutputJson->SetStringField(TEXT("name"), FuncOutput->OutputName.ToString());
            OutputJson->SetStringField(TEXT("expression_name"), FuncOutput->GetName());
            OutputJson->SetNumberField(TEXT("sort_priority"), FuncOutput->SortPriority);
            FuncOutputsArray.Add(MakeShared<FJsonValueObject>(OutputJson));
        }

        // Serialize all expressions
        auto ExprJson = MakeShared<FJsonObject>();
        ExprJson->SetStringField(TEXT("name"), Expr->GetName());
        ExprJson->SetStringField(TEXT("class"), Expr->GetClass()->GetName());
        ExprJson->SetNumberField(TEXT("pos_x"), Expr->MaterialExpressionEditorX);
        ExprJson->SetNumberField(TEXT("pos_y"), Expr->MaterialExpressionEditorY);
        FuncExpressionsArray.Add(MakeShared<FJsonValueObject>(ExprJson));
    }

    LayerResult->SetArrayField(TEXT("inputs"), FuncInputsArray);
    LayerResult->SetArrayField(TEXT("outputs"), FuncOutputsArray);
    LayerResult->SetArrayField(TEXT("expressions"), FuncExpressionsArray);
    LayerResult->SetNumberField(TEXT("expression_count"), FuncExpressionsArray.Num());

    FString LayerOutput;
    auto LayerWriter = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&LayerOutput);
    FJsonSerializer::Serialize(LayerResult, LayerWriter);
    return LayerOutput;
}
