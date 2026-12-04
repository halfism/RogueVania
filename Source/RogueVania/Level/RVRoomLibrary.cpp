#include "Level/RVRoomLibrary.h"

#include "RogueVania.h"

namespace
{
	FRVRoomChunk ParseChunk(FName Id, const FString& Tag, const TArray<FString>& Rows)
	{
		FRVRoomChunk Chunk;
		Chunk.Id = Id;
		Chunk.Tag = Tag;
		Chunk.Height = Rows.Num();
		Chunk.Width = Rows.Num() > 0 ? Rows[0].Len() : 0;
		Chunk.Cells.SetNumZeroed(Chunk.Width * Chunk.Height);

		for (int32 Row = 0; Row < Chunk.Height; ++Row)
		{
			const FString& Line = Rows[Row];
			for (int32 X = 0; X < Chunk.Width; ++X)
			{
				const TCHAR Ch = (X < Line.Len()) ? Line[X] : TEXT('#');
				uint8 Value = static_cast<uint8>(ERVCell::Empty);
				switch (Ch)
				{
				case TEXT('#'): Value = static_cast<uint8>(ERVCell::Solid); break;
				case TEXT('-'): Value = static_cast<uint8>(ERVCell::Platform); break;
				default:        Value = static_cast<uint8>(ERVCell::Empty); break;
				}
				Chunk.Cells[Row * Chunk.Width + X] = Value;
			}
		}

		// 门洞：扫两侧边缘列，连续的同符号行合成一个门。
		auto ScanDoors = [&Chunk, &Rows](int32 Col, TCHAR Mark, ERVDoorSide Side)
		{
			int32 Row = 0;
			while (Row < Chunk.Height)
			{
				const bool bIsDoor = (Col < Rows[Row].Len()) && (Rows[Row][Col] == Mark);
				if (!bIsDoor)
				{
					++Row;
					continue;
				}
				const int32 Start = Row;
				while (Row < Chunk.Height && Col < Rows[Row].Len() && Rows[Row][Col] == Mark)
				{
					++Row;
				}
				FRVDoorway Door;
				Door.Side = Side;
				Door.Y = Chunk.Height - 1 - (Row - 1);
				Door.Height = Row - Start;
				Chunk.Doors.Add(Door);
			}
		};
		ScanDoors(0, TEXT('<'), ERVDoorSide::Left);
		ScanDoors(Chunk.Width - 1, TEXT('>'), ERVDoorSide::Right);

		return Chunk;
	}

	TArray<FRVRoomChunk> BuildLibrary()
	{
		TArray<FRVRoomChunk> Lib;

		auto Add = [&Lib](const TCHAR* Id, const TCHAR* Tag, TArray<FString> Rows)
		{
			Lib.Add(ParseChunk(FName(Id), FString(Tag), Rows));
		};

		Add(TEXT("start_flat"), TEXT("start"), {
			TEXT("##############"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............>"),
			TEXT("#............>"),
			TEXT("#............>"),
			TEXT("##############"),
		});

		Add(TEXT("flat"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("<............>"),
			TEXT("<............>"),
			TEXT("<............>"),
			TEXT("##############"),
		});

		Add(TEXT("steps"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("<............>"),
			TEXT("<......###...>"),
			TEXT("<...######...>"),
			TEXT("##############"),
		});

		Add(TEXT("platforms_low"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("<..----..---->"),
			TEXT("<............>"),
			TEXT("<............>"),
			TEXT("##############"),
		});

		Add(TEXT("platforms_high"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#..------....#"),
			TEXT("#............#"),
			TEXT("<............>"),
			TEXT("<............>"),
			TEXT("<............>"),
			TEXT("##############"),
		});

		Add(TEXT("pillars"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#...#..#..#..#"),
			TEXT("<...#..#..#..>"),
			TEXT("<...#..#..#..>"),
			TEXT("<...#..#..#..>"),
			TEXT("##############"),
		});

		Add(TEXT("low_ceiling"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#.......######"),
			TEXT("#.......######"),
			TEXT("#.......######"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("<............>"),
			TEXT("<............>"),
			TEXT("<............>"),
			TEXT("##############"),
		});

		Add(TEXT("hanging"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#.....#......#"),
			TEXT("#.....#......#"),
			TEXT("<............>"),
			TEXT("<............>"),
			TEXT("<............>"),
			TEXT("##############"),
		});

		Add(TEXT("double_deck"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#......------#"),
			TEXT("#............#"),
			TEXT("<............>"),
			TEXT("<..------....>"),
			TEXT("<............>"),
			TEXT("##############"),
		});

		Add(TEXT("climb"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("<............>"),
			TEXT("<........###.>"),
			TEXT("<......#####.>"),
			TEXT("##############"),
		});

		Add(TEXT("treasure"), TEXT("treasure"), {
			TEXT("##############"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("<............>"),
			TEXT("<..----......>"),
			TEXT("<............>"),
			TEXT("##############"),
		});

		Add(TEXT("shop"), TEXT("shop"), {
			TEXT("##############"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("<............>"),
			TEXT("<............>"),
			TEXT("<............>"),
			TEXT("##############"),
		});

		Add(TEXT("end_flat"), TEXT("end"), {
			TEXT("##############"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("<............#"),
			TEXT("<............#"),
			TEXT("<............#"),
			TEXT("##############"),
		});

		// 抬高地板的房间：门在 Y=5，整块往下是实心岩体。
		// 专门用来验「房间原点 Z 不为 0 时门还能对上」。
		Add(TEXT("raised"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("<............>"),
			TEXT("<............>"),
			TEXT("<............>"),
			TEXT("##############"),
			TEXT("##############"),
			TEXT("##############"),
			TEXT("##############"),
			TEXT("##############"),
		});

		return Lib;
	}
}

namespace RVRoomLibrary
{
	const TArray<FRVRoomChunk>& Chunks()
	{
		static const TArray<FRVRoomChunk> Library = BuildLibrary();
		return Library;
	}

	void CollectByTag(const FString& Tag, TArray<int32>& OutIndices)
	{
		OutIndices.Reset();
		const TArray<FRVRoomChunk>& Library = Chunks();
		for (int32 i = 0; i < Library.Num(); ++i)
		{
			if (Library[i].Tag == Tag)
			{
				OutIndices.Add(i);
			}
		}
	}

	void Validate(TArray<FString>& OutProblems)
	{
		OutProblems.Reset();
		const TArray<FRVRoomChunk>& Library = Chunks();

		for (const FRVRoomChunk& Chunk : Library)
		{
			for (int32 Row = 0; Row < Chunk.Height; ++Row)
			{
				if (Chunk.Cells.Num() != Chunk.Width * Chunk.Height)
				{
					OutProblems.Add(FString::Printf(TEXT("%s: cell array size mismatch"), *Chunk.Id.ToString()));
					break;
				}
			}

			if (Chunk.Doors.Num() == 0)
			{
				OutProblems.Add(FString::Printf(TEXT("%s: no doorway"), *Chunk.Id.ToString()));
				continue;
			}

			for (const FRVDoorway& Door : Chunk.Doors)
			{
				const int32 X = (Door.Side == ERVDoorSide::Left) ? 0 : (Chunk.Width - 1);
				for (int32 i = 0; i < Door.Height; ++i)
				{
					if (Chunk.IsSolid(X, Door.Y + i))
					{
						OutProblems.Add(FString::Printf(TEXT("%s: door cell blocked at y=%d"),
							*Chunk.Id.ToString(), Door.Y + i));
					}
				}
				// 门洞脚下必须有地板，否则走出去就掉出房间
				if (!Chunk.IsSolid(X, Door.Y - 1))
				{
					OutProblems.Add(FString::Printf(TEXT("%s: no floor under door (side=%d y=%d)"),
						*Chunk.Id.ToString(), static_cast<int32>(Door.Side), Door.Y));
				}
			}
		}
	}
}
