# Contributing

```
cmake -B build && cmake --build build && ctest --test-dir build
```

- `src/scan.cpp` reads the disk, `src/snapshot.cpp` remembers it, `src/compare.cpp` finds the lines worth showing.
- `kPlaces` in `src/words.cpp` holds the advice for well-known places. New ones are very welcome. Please try the advice yourself before you send it, because people follow it.
- whatgrew never deletes anything. Please keep it that way.
