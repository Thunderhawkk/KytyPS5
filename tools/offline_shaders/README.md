# Local shader discovery

Read-only inventory and standalone decoding of locally accessible assets. These tools do not install shaders, create pipelines or enable live cache reuse. Use only assets you are authorized to inspect. Never distribute extracted game code, journals, catalogs or generated binaries.

Build in an existing Release configuration:

    cmake --build _Build/windows --config Release --target offline_shader_hash offline_shader_decode

Use a locally owned game directory and existing journal, with the emulator stopped. Replace the example paths with your own. On Linux use the corresponding shared library and executable names.

    python tools/offline_shaders/discover.py --hash-lib _Build/windows/offline_shader_hash.dll scan --game /path/to/game --journal /path/to/title.journal --output _Diagnostics/offline-shaders
    python tools/offline_shaders/prepare_decode.py pack --catalog _Diagnostics/offline-shaders/catalog.json --output _Diagnostics/offline-shaders/decode-input.bin --hash-lib _Build/windows/offline_shader_hash.dll
    _Build/windows/offline_shader_decode.exe _Diagnostics/offline-shaders/decode-input.bin _Diagnostics/offline-shaders/decode-report.csv
    python tools/offline_shaders/prepare_decode.py summary --catalog _Diagnostics/offline-shaders/catalog.json --report _Diagnostics/offline-shaders/decode-report.csv --output _Diagnostics/offline-shaders/decode-summary.json

Add --all-game-data to scan beyond the targeted file set. The optional extend_catalog.py command uses an existing catalog and a new output directory; check --help for arguments. Source sizes and timestamps are checked before reusing the inventory. The extractor and packer revalidate selected shader code and metadata before writing output. A successful decode does not establish successful compilation, correct live inputs or rendering compatibility.

Synthetic tests:

    python -B -m unittest discover -s tools/offline_shaders -p "test_*.py" -v
    _Build/windows/offline_shader_decode.exe --self-test

Keep all generated artifacts in ignored local directories. No experimental frontend, compute-plan or graphics-plan cache importers are included.
