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
				ERVDeco Deco = ERVDeco::Pipe;
				bool bDeco = false;
				switch (Ch)
				{
				case TEXT('#'): Value = static_cast<uint8>(ERVCell::Solid); break;
				case TEXT('-'): Value = static_cast<uint8>(ERVCell::Platform); break;
				case TEXT('p'): Deco = ERVDeco::Pipe;   bDeco = true; break;
				case TEXT('r'): Deco = ERVDeco::Rubble; bDeco = true; break;
				case TEXT('f'): Deco = ERVDeco::Torch;  bDeco = true; break;
				case TEXT('c'): Deco = ERVDeco::Chain;  bDeco = true; break;
				default:        Value = static_cast<uint8>(ERVCell::Empty); break;
				}
				Chunk.Cells[Row * Chunk.Width + X] = Value;

				// 装饰只进 Decorations，Cells 里仍然是 Empty —— 碰撞/指纹/box 数一个都不动
				if (bDeco)
				{
					FRVDecoration D;
					D.X = X;
					D.Y = Chunk.Height - 1 - Row;
					D.Kind = Deco;
					Chunk.Decorations.Add(D);
				}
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

		// 天花板洞：只认**最上面那一行**（Row 0）的连续 '^'。
		// 洞在 Cells 里是 Empty，所以碰撞/box 数/布局指纹都不受影响。
		{
			const FString& TopRow = Rows[0];
			int32 X = 0;
			while (X < Chunk.Width)
			{
				if (X >= TopRow.Len() || TopRow[X] != TEXT('^'))
				{
					++X;
					continue;
				}
				const int32 Start = X;
				while (X < TopRow.Len() && TopRow[X] == TEXT('^'))
				{
					++X;
				}
				FRVShaft Shaft;
				Shaft.X = Start;
				Shaft.Width = X - Start;
				Chunk.Shafts.Add(Shaft);
			}
		}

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
			TEXT("#........c...#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#f...........#"),
			TEXT("#............#"),
			TEXT("#............>"),
			TEXT("#............>"),
			TEXT("#....r.......>"),
			TEXT("##############"),
		});

		Add(TEXT("flat"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#............#"),
			TEXT("#..pp........#"),
			TEXT("#............#"),
			TEXT("#...........f#"),
			TEXT("#............#"),
			TEXT("<............>"),
			TEXT("<............>"),
			TEXT("<......r.....>"),
			TEXT("##############"),
		});

		Add(TEXT("steps"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#..........c.#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#..f.........#"),
			TEXT("#............#"),
			TEXT("<............>"),
			TEXT("<......###...>"),
			TEXT("<..r######...>"),
			TEXT("##############"),
		});

		Add(TEXT("platforms_low"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#.....c......#"),
			TEXT("#............#"),
			TEXT("#f...........#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("<..----..---->"),
			TEXT("<............>"),
			TEXT("<........r...>"),
			TEXT("##############"),
		});

		Add(TEXT("platforms_high"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#............#"),
			TEXT("#...........f#"),
			TEXT("#............#"),
			TEXT("#..------....#"),
			TEXT("#............#"),
			TEXT("<........p...>"),
			TEXT("<............>"),
			TEXT("<..r.........>"),
			TEXT("##############"),
		});

		Add(TEXT("pillars"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#....c...c...#"),
			TEXT("#............#"),
			TEXT("#f...........#"),
			TEXT("#............#"),
			TEXT("#...#..#..#..#"),
			TEXT("<...#..#..#..>"),
			TEXT("<...#..#..#..>"),
			TEXT("<...#.r#..#..>"),
			TEXT("##############"),
		});

		Add(TEXT("low_ceiling"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#.......######"),
			TEXT("#.......######"),
			TEXT("#.......######"),
			TEXT("#f.......c...#"),
			TEXT("#............#"),
			TEXT("<............>"),
			TEXT("<............>"),
			TEXT("<.........r..>"),
			TEXT("##############"),
		});

		Add(TEXT("hanging"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#.........c..#"),
			TEXT("#............#"),
			TEXT("#f...........#"),
			TEXT("#.....#......#"),
			TEXT("#.....#......#"),
			TEXT("<............>"),
			TEXT("<............>"),
			TEXT("<.......r....>"),
			TEXT("##############"),
		});

		Add(TEXT("double_deck"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#..c.........#"),
			TEXT("#f...........#"),
			TEXT("#............#"),
			TEXT("#......------#"),
			TEXT("#..........p.#"),
			TEXT("<............>"),
			TEXT("<..------....>"),
			TEXT("<........r...>"),
			TEXT("##############"),
		});

		Add(TEXT("climb"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#....c.......#"),
			TEXT("#............#"),
			TEXT("#...........f#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("<............>"),
			TEXT("<........###.>"),
			TEXT("<..r...#####.>"),
			TEXT("##############"),
		});

		// ---- 支线挂点（M6）----
		// 天花板开 4 格洞，房里一串左右交错的薄板梯子通到洞口。
		// 薄板是**单向**的（见 ARVLevelBuilder::AddBox），所以站着能穿过上一层的板子往上跳，
		// 这才是"1 格一层的梯子"能成立的原因 —— 实心薄板要求 2 格净空，跳高只有 1.7 格，根本爬不上去。
		//
		// 洞口正下方那一级（y=7 的 x=7,8）必须让开天花板：玩家站在那儿头顶是洞，才不会被顶穿。
		Add(TEXT("fork_shaft"), TEXT("fork"), {
			TEXT("#####^^^^#####"),
			TEXT("#......--....#"),
			TEXT("#....--......#"),
			TEXT("#......--....#"),
			TEXT("#..---.......#"),
			TEXT("<..---.......>"),
			TEXT("<......---...>"),
			TEXT("<..---.......>"),
			TEXT("##############"),
		});

		// 支线壁龛（宝箱）：**没有门**，唯一入口是脚下那行薄板 + 主房天花板洞。
		// 整行薄板是为了让玩家从洞里升上来后正好落住，回程靠"下+跳"漏下去。
		Add(TEXT("vault_treasure"), TEXT("vault_treasure"), {
			TEXT("##########"),
			TEXT("#........#"),
			TEXT("#........#"),
			TEXT("#...f....#"),
			TEXT("#........#"),
			TEXT("#--------#"),
		});

		// 支线壁龛（商店）：宽两格，才摆得下三格货架。
		Add(TEXT("vault_shop"), TEXT("vault_shop"), {
			TEXT("############"),
			TEXT("#..........#"),
			TEXT("#..........#"),
			TEXT("#....f.....#"),
			TEXT("#..........#"),
			TEXT("#----------#"),
		});

		Add(TEXT("treasure"), TEXT("treasure"), {
			TEXT("##############"),
			TEXT("#......c.....#"),
			TEXT("#............#"),
			TEXT("#f..........f#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("<............>"),
			TEXT("<..----......>"),
			TEXT("<..........r.>"),
			TEXT("##############"),
		});

		Add(TEXT("shop"), TEXT("shop"), {
			TEXT("##############"),
			TEXT("#............#"),
			TEXT("#f..........f#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("#...pp.......#"),
			TEXT("<............>"),
			TEXT("<............>"),
			TEXT("<............>"),
			TEXT("##############"),
		});

		Add(TEXT("end_flat"), TEXT("end"), {
			TEXT("##############"),
			TEXT("#.....c......#"),
			TEXT("#............#"),
			TEXT("#...........f#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("<............#"),
			TEXT("<............#"),
			TEXT("<...r........#"),
			TEXT("##############"),
		});

		// 抬高地板的房间：门在 Y=5，整块往下是实心岩体。
		// 专门用来验「房间原点 Z 不为 0 时门还能对上」。
		Add(TEXT("raised"), TEXT("straight"), {
			TEXT("##############"),
			TEXT("#...c........#"),
			TEXT("#...........f#"),
			TEXT("#............#"),
			TEXT("#............#"),
			TEXT("<............>"),
			TEXT("<............>"),
			TEXT("<......r.....>"),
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
				// 支线壁龛故意没有门：入口是脚下那行单向薄板 + 主房的天花板洞。
				if (!Chunk.Tag.StartsWith(TEXT("vault")))
				{
					OutProblems.Add(FString::Printf(TEXT("%s: no doorway"), *Chunk.Id.ToString()));
				}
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

			// 装饰件只允许落在空格上，且不能站在门洞那一列（否则门洞里会凭空多出东西）
			for (const FRVDecoration& Deco : Chunk.Decorations)
			{
				if (Chunk.CellAt(Deco.X, Deco.Y) != static_cast<uint8>(ERVCell::Empty))
				{
					OutProblems.Add(FString::Printf(TEXT("%s: deco on non-empty cell (%d,%d)"),
						*Chunk.Id.ToString(), Deco.X, Deco.Y));
				}
				if (Deco.X == 0 || Deco.X == Chunk.Width - 1)
				{
					OutProblems.Add(FString::Printf(TEXT("%s: deco in door column x=%d"),
						*Chunk.Id.ToString(), Deco.X));
				}
			}
		}
	}
}
