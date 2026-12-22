# whatgrew

Yesterday there were 40 GB free, today there are 5, and you installed nothing. Programs like WinDirStat show what is **big**. `whatgrew` remembers your disk and shows what **grew**. This is what it can look like:

```
> whatgrew
C:\: 95 GB, 619926 files, read in 76 s

Since 2026-12-15 19:31: +13 GB
  +9.8 GB  C:\System Volume Information
           Restore points. Search for "Create a restore point" > Configure to give them less space.
  +2.1 GB  C:\Users\me\AppData\Local\CrashDumps
           Records of crashed programs. You can delete them.
  +1.1 GB  C:\Users\me\AppData\Local\npm-cache
           Downloads of npm. "npm cache clean --force" removes them.

Smaller now:
  -1.4 GB  C:\Users\me\Downloads\film.mkv  (gone)
```

Every line stands for its own bytes, nothing is counted twice, and the folder is as exact as it makes sense. For about 35 well-known places it says what they are and how to make them smaller safely. It never deletes anything itself.

## Use

Download the file for your system from [Releases](https://github.com/z00mggwp/whatgrew/releases) and start it in a terminal.

```
whatgrew                    the disk of Windows, or your home folder on Linux
whatgrew D:\                another disk or folder
whatgrew --since 7          compare with the state of a week ago
whatgrew --min 10M          smaller things too, 50M is normal
whatgrew --days 7           what is new this week, works the first time too
whatgrew --history          list saved sizes, oldest first, without a new scan
```

History prints one line per readable snapshot: its local timestamp, total size, and
the immediate subfolder with the largest net growth since the previous readable snapshot.
It does not save or remove snapshots, and cannot be combined with `--days`, `--since` or `--min`.

The first time there is nothing to compare with yet. `--days` helps until then: it looks at the dates of the files.

It is most useful if it runs by itself. Once a week on Windows:

```
schtasks /create /tn whatgrew /sc weekly /tr "C:\Tools\whatgrew.exe"
```

As administrator or root it sees more folders.

## Good to know

- It remembers names and sizes of folders and of files over 1 MB, about 5 MB for a whole disk, and keeps the last 20 states. They stay on your computer, in `%LOCALAPPDATA%\whatgrew` or `~/.local/share/whatgrew`. Nothing is sent.
- Links are not followed, and other disks are not counted. Files that are only in the cloud (OneDrive) count as nothing, because they take no space.
- On Windows, files with several names (hard links, mostly in `C:\Windows\WinSxS`) are counted once per name. The size of `C:\Windows` looks too big because of that, as in Explorer. The growth is still useful.
- A folder that could be read only one of the two times is left out, not shown as gone.
- Windows and Linux are tested. macOS should work if you build it yourself, but I have not tried.

## Build

```
cmake -B build
cmake --build build --config Release
```

It needs a compiler for C++17 and nothing else.

MIT
