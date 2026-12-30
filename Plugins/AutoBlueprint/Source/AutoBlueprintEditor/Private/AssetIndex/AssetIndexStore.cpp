#include "AssetIndex/AssetIndexStore.h"

#include "AssetIndex/ResourceIndex.h"
#include "AssetIndex/IndexTypes.h"
#include "AssetIndex/WidgetIndex.h"
#include "AutoBlueprintLog.h"
#include "AutoBlueprintText.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Writeback/LayoutExport.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace AutoBlueprint::AssetIndex
{
	FString IndexFilename()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), TEXT("UIBlueprintResources/AssetIndex.json"));
	}

	void FIndexRecord::MergeMissing(const FIndexRecord& Previous)
	{
		if (Properties || Previous.Properties)
		{
			return;
		}

		if (Size.X <= 0 || Size.Y <= 0)
		{
			Size = Previous.Size;
		}

		if (!bKnownImport)
		{
			SourceFile = Previous.SourceFile;
			SourceHash = Previous.SourceHash;
		}
		else if (SourceFile.IsEmpty() && !SourceHash.IsEmpty() && SourceHash == Previous.SourceHash)
		{
			SourceFile = Previous.SourceFile;
		}
	}

	static FString PropertyText(const TSharedPtr<FJsonObject>& Properties, const FString& Key)
	{
		FString Json;

		if (Properties && Properties->HasField(Key))
		{
			// Wrap scalar and compound fields alike so the preview distinguishes empty strings from missing values.
			const TArray<TSharedPtr<FJsonValue>> Values = { Properties->Values.FindChecked(Key) };

			FJsonSerializer::Serialize(Values, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json));
			Json = Json.Mid(1, Json.Len() - 2);
		}

		return Json;
	}

	FString FIndexRecord::ChangesFrom(const FIndexRecord& Previous) const
	{
		// Unchanged records in a merged snapshot share their immutable properties.
		if (Properties && Properties == Previous.Properties && Type == Previous.Type && bReusable == Previous.bReusable)
		{
			return FString();
		}

		FString Changes;

		auto Compare = [&Changes](const TCHAR* Field, const FString& Before, const FString& After)
		{
			if (!Before.Equals(After, ESearchCase::CaseSensitive))
			{
				Changes += FString::Printf(TEXT("\n    %s   %s → %s"), Field,
					Before.IsEmpty() ? TEXT("—") : *Before, After.IsEmpty() ? TEXT("—") : *After);
			}
		};

		if (Properties || Previous.Properties)
		{
			Compare(TEXT("type"), Previous.Type, Type);
			Compare(TEXT("is_reusable"), Previous.bReusable ? TEXT("true") : TEXT("false"), bReusable ? TEXT("true") : TEXT("false"));

			for (const TCHAR* Key : { TEXT("class_path"), TEXT("description"), TEXT("tags"), TEXT("design_size"),
				TEXT("named_slots"), TEXT("exposed_properties"), TEXT("preview_file"), TEXT("material_domain"),
				TEXT("parent"), TEXT("namespace"), TEXT("entries_file") })
			{
				Compare(Key, PropertyText(Previous.Properties, Key), PropertyText(Properties, Key));
			}

			return Changes;
		}

		Compare(TEXT("source_file"), Previous.SourceFile, SourceFile);
		Compare(TEXT("source_hash (MD5)"), Previous.SourceHash, SourceHash);
		Compare(TEXT("width"), Previous.Size.X ? FString::FromInt(Previous.Size.X) : FString(), Size.X ? FString::FromInt(Size.X) : FString());
		Compare(TEXT("height"), Previous.Size.Y ? FString::FromInt(Previous.Size.Y) : FString(), Size.Y ? FString::FromInt(Size.Y) : FString());

		return Changes;
	}

	static FString AssetName(const FString& Path)
	{
		return FPackageName::ObjectPathToObjectName(Path);
	}

	static bool ReadProperties(const FJsonObject& Object, FIndexRecord& Record)
	{
		int32 Count = 0;

		if (Object.HasField(TEXT("source_file")))
		{
			if (!Object.HasTypedField<EJson::String>(TEXT("source_file")))
			{
				return false;
			}

			Record.SourceFile = Object.GetStringField(TEXT("source_file"));

			const FString& Path = Record.SourceFile;

			if (Path.IsEmpty() || !FPaths::IsRelative(Path) || Path.Contains(TEXT("\\")) || Path.Contains(TEXT(":"))
				|| Path.Contains(TEXT("//")) || Path.EndsWith(TEXT("/")) || (TEXT("/") + Path + TEXT("/")).Contains(TEXT("/../"))
				|| (TEXT("/") + Path + TEXT("/")).Contains(TEXT("/./")))
			{
				return false;
			}

			++Count;
		}

		if (Object.HasField(TEXT("source_hash")))
		{
			if (!Object.HasTypedField<EJson::String>(TEXT("source_hash"))
				|| !Object.HasTypedField<EJson::String>(TEXT("hash_algorithm"))
				|| !Object.GetStringField(TEXT("hash_algorithm")).Equals(TEXT("MD5"), ESearchCase::CaseSensitive))
			{
				return false;
			}

			Record.SourceHash = Object.GetStringField(TEXT("source_hash"));

			if (Record.SourceHash.Len() != 32)
			{
				return false;
			}

			for (const TCHAR Digit : Record.SourceHash)
			{
				if (!FChar::IsHexDigit(Digit))
				{
					return false;
				}
			}

			Count += 2;
		}

		if (Object.HasField(TEXT("width")))
		{
			if (!Object.HasTypedField<EJson::Number>(TEXT("width")) || !Object.HasTypedField<EJson::Number>(TEXT("height")))
			{
				return false;
			}

			const double Width = Object.GetNumberField(TEXT("width"));
			const double Height = Object.GetNumberField(TEXT("height"));

			if (!(Width >= 1 && Width <= MAX_int32 && Height >= 1 && Height <= MAX_int32)
				|| Width != int32(Width) || Height != int32(Height))
			{
				return false;
			}

			Record.Size = FIntPoint(int32(Width), int32(Height));
			Count += 2;
		}

		// Refuse unknown fields so an older editor cannot silently discard newer data.
		return Count == Object.Values.Num();
	}

	static bool UniqueKeys(const FString& Json)
	{
		const auto Reader = TJsonReaderFactory<>::Create(Json);
		TArray<TSet<FString>> Keys;
		TArray<bool> Objects;
		TArray<FString> Parents;
		EJsonNotation Token;

		while (Reader->ReadNext(Token))
		{
			if (Token == EJsonNotation::Error)
			{
				return false;
			}

			if (Token == EJsonNotation::ObjectEnd || Token == EJsonNotation::ArrayEnd)
			{
				if (Keys.IsEmpty())
				{
					return false;
				}

				Objects.Pop();
				Parents.Pop();
				Keys.Pop();
				continue;
			}

			if (!Keys.IsEmpty() && Objects.Last())
			{
				const FString& Key = Reader->GetIdentifier();
				bool bDuplicate = false;

				// FString maps ignore case, but JSON field names and the offline reader do not.
				const bool bFreeKey = Keys.Num() == 2 || Parents.Last() == TEXT("members")
					|| Parents.Last() == TEXT("exposed_properties") || Parents.Contains(TEXT("defaults"));

				if (!bFreeKey && !Key.Equals(Key.ToLower(), ESearchCase::CaseSensitive))
				{
					return false;
				}

				Keys.Last().Add(Key.ToLower(), &bDuplicate);
				if (bDuplicate)
				{
					return false;
				}
			}

			if (Token == EJsonNotation::ObjectStart || Token == EJsonNotation::ArrayStart)
			{
				Parents.Add(Reader->GetIdentifier());
				Objects.Add(Token == EJsonNotation::ObjectStart);
				Keys.AddDefaulted();

				if (Keys.Num() > 48)
				{
					return false;
				}
			}
		}

		return Keys.IsEmpty() && Reader->GetErrorMessage().IsEmpty();
	}

	static bool Decode(const TArray<uint8>& Bytes, FRecords& Records, int32& Version, FIndexTypes& Types, FString& Error)
	{
		if (Bytes.IsEmpty() || Bytes.Contains(0))
		{
			return false;
		}

		const FUTF8ToTCHAR Decoded(reinterpret_cast<const UTF8CHAR*>(Bytes.GetData()), Bytes.Num());
		const FString Json(Decoded.Length(), Decoded.Get());
		const FTCHARToUTF8 Encoded(*Json);
		TSharedPtr<FJsonObject> Root;

		if (Encoded.Length() != Bytes.Num() || FMemory::Memcmp(Encoded.Get(), Bytes.GetData(), Bytes.Num()) != 0
			|| !UniqueKeys(Json) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root)
			|| !Root || !Root->HasTypedField<EJson::Number>(TEXT("version"))
			|| (Root->GetNumberField(TEXT("version")) != 1 && Root->GetNumberField(TEXT("version")) != 2 && Root->GetNumberField(TEXT("version")) != 3)
			|| !Root->HasTypedField<EJson::Object>(TEXT("assets")))
		{
			return false;
		}

		Version = static_cast<int32>(Root->GetNumberField(TEXT("version")));

		if (Root->Values.Num() != (Version == 3 ? 3 : 2))
		{
			return false;
		}

		if (Version == 3)
		{
			if (!Root->HasTypedField<EJson::Object>(TEXT("types")))
			{
				return false;
			}

			Types = Root->GetObjectField(TEXT("types"))->Values;
		}

		for (const auto& Pair : Root->GetObjectField(TEXT("assets"))->Values)
		{
			if (Pair.Value->Type != EJson::Object || !Pair.Key.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive)
				|| Pair.Key.Len() >= NAME_SIZE || !FPackageName::IsValidObjectPath(Pair.Key)
				|| Pair.Key.Contains(TEXT(":")) || Pair.Key.EndsWith(TEXT(".")))
			{
				return false;
			}

			const auto& Item = Pair.Value->AsObject();

			if (!Item->HasTypedField<EJson::String>(TEXT("name"))
				|| !Item->HasTypedField<EJson::String>(TEXT("object_path")) || !Item->HasTypedField<EJson::String>(TEXT("type"))
				|| !Item->HasTypedField<EJson::Object>(TEXT("properties")) || !Pair.Key.Contains(TEXT("."))
				|| !Item->GetStringField(TEXT("object_path")).Equals(Pair.Key, ESearchCase::CaseSensitive)
				|| !Item->GetStringField(TEXT("name")).Equals(AssetName(Pair.Key), ESearchCase::CaseSensitive))
			{
				return false;
			}

			const FString Type = Item->GetStringField(TEXT("type"));
			FIndexRecord& Record = Records.Add(Pair.Key);

			Record.Type = Type;

			if (Type.Equals(TEXT("WidgetBlueprint"), ESearchCase::CaseSensitive))
			{
				if (Item->Values.Num() != 5 || !Item->HasTypedField<EJson::Boolean>(TEXT("is_reusable")))
				{
					return false;
				}

				Record.bReusable = Item->GetBoolField(TEXT("is_reusable"));
				Record.Properties = Item->GetObjectField(TEXT("properties"));

				if (!ValidWidgetProperties(Pair.Key, Record, Version == 3))
				{
					return false;
				}
			}
			else if (Version >= 2 && !Type.Equals(TEXT("Texture2D"), ESearchCase::CaseSensitive))
			{
				Record.Properties = Item->GetObjectField(TEXT("properties"));

				if (Item->Values.Num() != 4 || !ValidResourceProperties(Pair.Key, Record))
				{
					return false;
				}
			}
			else if (!Type.Equals(TEXT("Texture2D"), ESearchCase::CaseSensitive) || Item->Values.Num() != 4
				|| !ReadProperties(*Item->GetObjectField(TEXT("properties")), Record))
			{
				return false;
			}
		}

		return Version < 3 || ValidateIndexTypes(Records, Types, Error);
	}

	static bool SameContents(const FRecords& Before, const FRecords& After)
	{
		if (Before.Num() != After.Num())
		{
			return false;
		}

		for (const auto& Pair : Before)
		{
			const FIndexRecord* Current = After.Find(Pair.Key);

			if (!Current || !Current->ChangesFrom(Pair.Value).IsEmpty())
			{
				return false;
			}
		}

		return true;
	}

	static FString Encode(const FRecords& Records, const FIndexTypes& Types, bool bV3)
	{
		TArray<FString> Paths;
		FString Json;
		auto Writer = TJsonWriterFactory<>::Create(&Json);

		Records.GetKeys(Paths);
		Paths.Sort();

		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("version"), bV3 ? 3 : 2);

		if (bV3)
		{
			Writer->WriteObjectStart(TEXT("types"));

			for (const auto& Pair : Types)
			{
				FJsonSerializer::Serialize(Pair.Value, Pair.Key, Writer, false);
			}

			Writer->WriteObjectEnd();
		}

		Writer->WriteObjectStart(TEXT("assets"));

		for (const FString& Path : Paths)
		{
			const FIndexRecord& Item = Records.FindChecked(Path);

			Writer->WriteObjectStart(Path);
			Writer->WriteValue(TEXT("name"), AssetName(Path));
			Writer->WriteValue(TEXT("object_path"), Path);

			if (Item.Properties)
			{
				const TSharedPtr<FJsonValue> Properties = MakeShared<FJsonValueObject>(bV3 ? Item.Properties : LegacyProperties(Item.Properties));

				Writer->WriteValue(TEXT("type"), Item.Type);

				if (Item.Type == TEXT("WidgetBlueprint"))
				{
					Writer->WriteValue(TEXT("is_reusable"), Item.bReusable);
				}

				FJsonSerializer::Serialize(Properties, TEXT("properties"), Writer, false);
				Writer->WriteObjectEnd();
				continue;
			}

			Writer->WriteValue(TEXT("type"), TEXT("Texture2D"));
			Writer->WriteObjectStart(TEXT("properties"));

			if (!Item.SourceFile.IsEmpty())
			{
				Writer->WriteValue(TEXT("source_file"), Item.SourceFile);
			}

			if (!Item.SourceHash.IsEmpty())
			{
				Writer->WriteValue(TEXT("source_hash"), Item.SourceHash);
				Writer->WriteValue(TEXT("hash_algorithm"), TEXT("MD5"));
			}

			if (Item.Size.X > 0 && Item.Size.Y > 0)
			{
				Writer->WriteValue(TEXT("width"), Item.Size.X);
				Writer->WriteValue(TEXT("height"), Item.Size.Y);
			}

			Writer->WriteObjectEnd();
			Writer->WriteObjectEnd();
		}

		Writer->WriteObjectEnd();
		Writer->WriteObjectEnd();
		Writer->Close();

		return Json.Replace(TEXT("\r\n"), TEXT("\n")) + TEXT("\n");
	}

	bool FSnapshot::Matches(const FString& File) const
	{
		TArray<uint8> Current;

		return bExists ? FFileHelper::LoadFileToArray(Current, *File) && Current == Bytes
			: !FPaths::FileExists(File) && !FPaths::DirectoryExists(File);
	}

	bool ReadIndex(const FString& File, FSnapshot& Snapshot, FString& Error)
	{
		Snapshot = FSnapshot();
		Snapshot.bExists = FPaths::FileExists(File);

		if (FPaths::DirectoryExists(File) || (Snapshot.bExists && !FFileHelper::LoadFileToArray(Snapshot.Bytes, *File)))
		{
			Error = Ui(TEXT("Cannot read the index."), TEXT("无法读取索引。"));
			return false;
		}

		FString Detail;

		if (Snapshot.bExists && !Decode(Snapshot.Bytes, Snapshot.Records, Snapshot.Version, Snapshot.Types, Detail))
		{
			Error = Detail.IsEmpty() ? Ui(TEXT("Invalid index. Restore version 1, 2 or 3."), TEXT("索引损坏，请恢复有效的版本 1、2 或 3 文件。")) : Detail;
			return false;
		}

		return true;
	}

	// Table keys are case-sensitive text identifiers. Use the streaming reader so
	// "Buy" and "buy" never collapse into one FString map entry.
	static bool ValidTable(const TArray<uint8>& Bytes, const FString& Owner)
	{
		if (Bytes.IsEmpty() || Bytes.Contains(0))
		{
			return false;
		}

		const FUTF8ToTCHAR Decoded(reinterpret_cast<const UTF8CHAR*>(Bytes.GetData()), Bytes.Num());
		const FString Json(Decoded.Length(), Decoded.Get());
		const FTCHARToUTF8 Encoded(*Json);

		if (Encoded.Length() != Bytes.Num() || FMemory::Memcmp(Encoded.Get(), Bytes.GetData(), Bytes.Num()) != 0)
		{
			return false;
		}

		const auto Reader = TJsonReaderFactory<>::Create(Json);
		TArray<FString> Keys;
		EJsonNotation Token;
		int32 Depth = 0;
		bool bVersion = false;
		bool bOwner = false;
		bool bEntries = false;

		while (Reader->ReadNext(Token))
		{
			const FString& Key = Reader->GetIdentifier();

			if (Token == EJsonNotation::ObjectEnd && Depth > 0)
			{
				--Depth;
			}
			else if (Depth == 0 && Token == EJsonNotation::ObjectStart && !bVersion && !bOwner && !bEntries)
			{
				++Depth;
			}
			else if (Depth == 1 && Token == EJsonNotation::Number && !bVersion
				&& Key.Equals(TEXT("version"), ESearchCase::CaseSensitive) && Reader->GetValueAsNumber() == 1)
			{
				bVersion = true;
			}
			else if (Depth == 1 && Token == EJsonNotation::String && !bOwner
				&& Key.Equals(TEXT("object_path"), ESearchCase::CaseSensitive)
				&& Reader->GetValueAsString().Equals(Owner, ESearchCase::CaseSensitive))
			{
				bOwner = true;
			}
			else if (Depth == 1 && Token == EJsonNotation::ObjectStart && !bEntries
				&& Key.Equals(TEXT("entries"), ESearchCase::CaseSensitive))
			{
				bEntries = true;
				++Depth;
			}
			else if (Depth == 2 && Token == EJsonNotation::String && !Key.IsEmpty())
			{
				Keys.Add(Key);
			}
			else
			{
				return false;
			}
		}

		// String table keys that differ only by case are distinct.
		Keys.Sort([](const FString& A, const FString& B)
		{
			return A.Compare(B, ESearchCase::CaseSensitive) < 0;
		});

		for (int32 Index = 1; Index < Keys.Num(); ++Index)
		{
			if (Keys[Index - 1].Equals(Keys[Index], ESearchCase::CaseSensitive))
			{
				return false;
			}
		}

		return Depth == 0 && bVersion && bOwner && bEntries && Reader->GetErrorMessage().IsEmpty();
	}

	static bool SafeTableLocation(const FString& File, const FString& Table)
	{
		std::error_code Status;
		const auto Root = std::filesystem::weakly_canonical(WritebackFile::NativePath(FPaths::GetPath(File)), Status);

		if (Status)
		{
			return false;
		}

		const auto Actual = std::filesystem::weakly_canonical(WritebackFile::NativePath(Table), Status);
		const auto Relative = Actual.lexically_relative(Root);

		return !Status && !Relative.empty() && *Relative.begin() == "StringTables"
			&& Actual == Root / WritebackFile::NativePath(Table.Mid(FPaths::GetPath(File).Len() + 1));
	}

	bool FTableWrites::Prepare(const FString& File, const FRecords& Found, FString& Error)
	{
		Files.Reset();
		Changes.Reset();

		for (const auto& Pair : Found)
		{
			if (Pair.Value.Entries.IsEmpty())
			{
				continue;
			}

			const FString Relative = TableFile(Pair.Key);
			const FString Target = FPaths::GetPath(File) / Relative.RightChop(UE_ARRAY_COUNT(TEXT("UIBlueprintResources/")) - 1);
			FTableWrite& Table = Files.AddDefaulted_GetRef();
			const FTCHARToUTF8 Utf8(*Pair.Value.Entries);

			Table.File = Target;
			Table.Bytes.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
			Table.Before.bExists = FPaths::FileExists(Target);

			if (!SafeTableLocation(File, Target) || FPaths::DirectoryExists(Target)
				|| !ValidTable(Table.Bytes, Pair.Key)
				|| (Table.Before.bExists && (!FFileHelper::LoadFileToArray(Table.Before.Bytes, *Target)
					|| !ValidTable(Table.Before.Bytes, Pair.Key))))
			{
				Error = Ui(TEXT("Unsafe, unreadable or mismatched table file. Check it before rebuilding. "),
					TEXT("明细路径、文件内容或所属资产异常，请核对后重建。")) + Target;
				return false;
			}

			if (Table.Bytes != Table.Before.Bytes)
			{
				Changes.Add(Relative);
			}
		}

		Changes.Sort();
		return true;
	}

	bool FTableWrites::Matches(const FString& File) const
	{
		for (const FTableWrite& Table : Files)
		{
			if (!SafeTableLocation(File, Table.File) || !Table.Before.Matches(Table.File))
			{
				return false;
			}
		}

		return true;
	}

	static EWriteResult PublishFile(const FString& File, const FSnapshot& Original, const TArray<uint8>& Bytes, FString& Error)
	{
		IFileManager& Files = IFileManager::Get();

		if (!Original.Matches(File))
		{
			// content of target JSON file has been changed, can not overwrite directly.
			return EWriteResult::Changed;
		}

		if (Original.bExists && Files.IsReadOnly(*File))
		{
			Error = Ui(TEXT("The index is read-only."), TEXT("索引文件只读。"));
			return EWriteResult::Failed;
		}

		const FString Directory = FPaths::GetPath(File);
		const FString Temp = Directory / (FGuid::NewGuid().ToString() + TEXT(".tmp")); // create a .tmp file under the same directory.
		ON_SCOPE_EXIT
		{
			Files.Delete(*Temp, false);
		};

		TArray<uint8> Check;

		if ((!Files.DirectoryExists(*Directory) && !Files.MakeDirectory(*Directory, true))
			|| !FFileHelper::SaveArrayToFile(Bytes, *Temp, &Files, FILEWRITE_NoReplaceExisting)
			|| !FFileHelper::LoadFileToArray(Check, *Temp) || Check != Bytes)
		{
			Error = Ui(TEXT("Cannot write or validate the temporary index."), TEXT("无法写入或验证临时索引。"));
			return EWriteResult::Failed;
		}

		if (!Original.Matches(File))
		{
			return EWriteResult::Changed;
		}

		std::error_code Status;

		if (Original.bExists)
		{
			std::filesystem::rename(WritebackFile::NativePath(Temp), WritebackFile::NativePath(File), Status);

			if (!Status)
			{
				return EWriteResult::Success;
			}
		}
		else
		{
#if PLATFORM_WINDOWS
			if (::MoveFileW(*Temp, *File))
#else
			std::filesystem::create_hard_link(WritebackFile::NativePath(Temp), WritebackFile::NativePath(File), Status);
			if (!Status)
#endif
			{
				return EWriteResult::Success;
			}

			if (Files.FileExists(*File))
			{
				return EWriteResult::Changed;
			}
		}

		Error = Ui(TEXT("Cannot publish the index. Check file permissions and locks."), TEXT("无法替换索引，请检查文件权限及占用情况。"));
		return EWriteResult::Failed;
	}

	EWriteResult WriteIndex(const FString& File, const FSnapshot& Original, const FRecords& Updated, FString& Error,
		const FTableWrites& Tables, bool bRebuild, bool bClean)
	{
		if (!Original.Matches(File) || !Tables.Matches(File))
		{
			return EWriteResult::Changed;
		}

		if (Original.bExists && IFileManager::Get().IsReadOnly(*File))
		{
			Error = Ui(TEXT("The index is read-only."), TEXT("索引文件只读。"));
			return EWriteResult::Failed;
		}

		const bool bV3 = !Original.bExists || Original.Version == 3 || bRebuild;
		FIndexTypes Types;

		if (bV3 && !GatherIndexTypes(Updated, Types, Error))
		{
			return EWriteResult::Failed;
		}

		bool bTypesChanged = false;

		if (bV3 && !bClean)
		{
			for (const auto& Pair : Original.Types)
			{
				if (const auto* Current = Types.Find(Pair.Key))
				{
					bTypesChanged |= !FJsonValue::CompareEqual(**Current, *Pair.Value);
				}
				else
				{
					Types.Add(Pair.Key, Pair.Value);
				}
			}

			Types.KeySort([](const FString& A, const FString& B) { return A < B; });
		}

		const bool bWriteMain = Original.Version != (bV3 ? 3 : 2) || bTypesChanged
			|| Types.Num() != Original.Types.Num() || !SameContents(Original.Records, Updated);
		TArray<uint8> Bytes;

		if (bWriteMain)
		{
			const FString Json = Encode(Updated, Types, bV3);
			const FTCHARToUTF8 Utf8(*Json);
			FRecords Check;
			int32 Version = 0;

			Bytes.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());

			FIndexTypes CheckTypes;
			FString Detail;

			if (!Decode(Bytes, Check, Version, CheckTypes, Detail))
			{
				Error = Detail.IsEmpty() ? Ui(TEXT("Cannot validate updated index."), TEXT("更新后的索引校验失败。")) : Detail;
				return EWriteResult::Failed;
			}
		}

		TArray<FString> Published;
		auto Failure = [&](EWriteResult Result, const FString& Target)
		{
			if (Published.IsEmpty())
			{
				Error += TEXT(" ") + Target;
				return Result;
			}

			Error += FString(Ui(TEXT("\nAlready written: "), TEXT("\n已写入："))) + FString::Join(Published, TEXT(", "))
				+ Ui(TEXT("\nRebuild to repair remaining files starting with "), TEXT("\n请重建修复剩余文件，首个未完成文件为 ")) + Target;
			return EWriteResult::Failed;
		};

		for (const FTableWrite& Table : Tables.Files)
		{
			if (Table.Bytes == Table.Before.Bytes)
			{
				continue;
			}

			if (!Original.Matches(File) || !SafeTableLocation(File, Table.File))
			{
				return Failure(EWriteResult::Changed, Table.File);
			}

			const EWriteResult Result = PublishFile(Table.File, Table.Before, Table.Bytes, Error);

			if (Result != EWriteResult::Success)
			{
				return Failure(Result, Table.File);
			}

			Published.Add(Table.File);
		}

		for (const FTableWrite& Table : Tables.Files)
		{
			TArray<uint8> Current;

			if (!SafeTableLocation(File, Table.File) || !FFileHelper::LoadFileToArray(Current, *Table.File) || Current != Table.Bytes)
			{
				return Failure(EWriteResult::Changed, Table.File);
			}
		}

		if (!bWriteMain)
		{
			return Original.Matches(File) ? EWriteResult::Success : Failure(EWriteResult::Changed, File);
		}

		const EWriteResult Result = PublishFile(File, Original, Bytes, Error);

		if (Result != EWriteResult::Success)
		{
			return Failure(Result, File);
		}

		for (const auto& Pair : Original.Records)
		{
			if (Pair.Value.Type == TEXT("StringTable") && (!Updated.Contains(Pair.Key)
				|| Updated.FindChecked(Pair.Key).Type != TEXT("StringTable")))
			{
				UE_LOG(LogAutoBlueprint, Warning, TEXT("%s %s"), Ui(TEXT("Review retained string table file:"),
					TEXT("请核对保留的字符串表明细：")), *TableFile(Pair.Key));
			}
		}

		return EWriteResult::Success;
	}

	//@File: path of AssetIndex.json
	bool MergeSaved(const FString& File, const FRecords& Saved, FString& Error)
	{
		for (int32 Attempt = 0; Attempt < 3; ++Attempt)
		{
			FSnapshot Original;

			// Get asset indices already in AssetIndex.json
			if (!ReadIndex(File, Original, Error))
			{
				return false;
			}

			if (Original.bExists && Original.Version < 3)
			{
				UE_LOG(LogAutoBlueprint, Log, TEXT("%s"), Ui(TEXT("Rebuild the index for v3 type information."), TEXT("请重建索引以获取 v3 类型信息。")));
			}

			FRecords Updated = Original.Records;

			// Merge new asset indices.
			for (const auto& Pair : Saved)
			{
				FIndexRecord Item = Pair.Value;

				if (const FIndexRecord* Previous = Original.Records.Find(Pair.Key))
				{
					Item.MergeMissing(*Previous);
				}

				Updated.Add(Pair.Key, MoveTemp(Item));
			}

			FTableWrites Tables;

			if (!Tables.Prepare(File, Saved, Error))
			{
				return false;
			}

			const EWriteResult Result = WriteIndex(File, Original, Updated, Error, Tables);

			if (Result != EWriteResult::Changed)
			{
				return Result == EWriteResult::Success;
			}
		}

		Error = Ui(TEXT("The index keeps changing. Retry the save or rebuild."), TEXT("索引持续变化，请重试保存或重建。"));
		return false;
	}
}
