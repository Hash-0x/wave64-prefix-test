// Archivo temporal de 2 GB que se lee sin la caché de Windows. Se incluye desde streaming.h (--disk).
#pragma once

class DiskFile {
public:
    static constexpr UINT kTiles = 32768;  // 2 GB en teselas de 64 KB

    // Un grupo de peticiones que se esperan juntas.
    struct Batch {
        struct Request : OVERLAPPED {
            Batch* owner;
            DWORD  bytes;
        };
        std::deque<Request> requests;  // deque: las direcciones no cambian al añadir
        size_t pending = 0;
    };

    std::vector<uint32_t> sums;  // suma de control de cada tesela

    DiskFile(const fs::path& dir, const std::vector<uint8_t>& patterns) : sums(kTiles) {
        constexpr UINT64 kBytes = static_cast<UINT64>(kTiles) * kTileBytes;
        if (fs::space(dir).available < kBytes + (UINT64{4} << 30))
            throw std::runtime_error("Hacen falta 6 GB libres en " + dir.string());
        // CREATE_NEW no pisa un archivo existente; DELETE_ON_CLOSE lo borra aunque el programa muera.
        const fs::path path = dir / ("wave64_stream_" + std::to_string(GetCurrentProcessId()) + ".tmp");
        file_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                            FILE_FLAG_NO_BUFFERING | FILE_FLAG_OVERLAPPED | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        if (file_ == INVALID_HANDLE_VALUE) Fail("CreateFileW");
        port_ = CreateIoCompletionPort(file_, nullptr, 0, 1);
        if (!port_) Fail("CreateIoCompletionPort");
        FILE_END_OF_FILE_INFO eof{};
        eof.EndOfFile.QuadPart = static_cast<LONGLONG>(kBytes);
        if (!SetFileInformationByHandle(file_, FileEndOfFileInfo, &eof, sizeof(eof))) Fail("SetFileInformationByHandle");

        constexpr UINT kChunk = 64;  // teselas por escritura: 4 MB
        auto* buffer = static_cast<uint8_t*>(VirtualAlloc(nullptr, kChunk * kTileBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!buffer) Fail("VirtualAlloc");
        Batch batch;
        for (UINT first = 0; first < kTiles; first += kChunk) {
            for (UINT i = 0; i < kChunk; ++i) {
                const UINT tile = first + i;
                uint8_t* dst = buffer + static_cast<size_t>(i) * kTileBytes;
                for (size_t b = 0; b < kTileBytes; b += 4) {
                    uint32_t word;
                    std::memcpy(&word, patterns.data() + (static_cast<size_t>(tile) * kTileBytes + b) % patterns.size(), 4);
                    word ^= Hash(tile);  // todas las teselas son distintas
                    std::memcpy(dst + b, &word, 4);
                }
                sums[tile] = TileSum(dst);
            }
            Submit(batch, static_cast<UINT64>(first) * kTileBytes, kChunk * kTileBytes, buffer, true);
            Wait(batch);
        }
        VirtualFree(buffer, 0, MEM_RELEASE);
        if (!FlushFileBuffers(file_)) Fail("FlushFileBuffers");
    }
    DiskFile(const DiskFile&) = delete;
    DiskFile& operator=(const DiskFile&) = delete;
    ~DiskFile() {
        if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
        if (port_) CloseHandle(port_);
    }

    void Read(Batch& batch, UINT64 offset, DWORD bytes, uint8_t* dst) { Submit(batch, offset, bytes, dst, false); }

    void Wait(Batch& batch) {
        while (batch.pending > 0) {
            OVERLAPPED_ENTRY entries[64];
            ULONG count = 0;
            if (!GetQueuedCompletionStatusEx(port_, entries, 64, &count, INFINITE, FALSE)) Fail("GetQueuedCompletionStatusEx");
            for (ULONG i = 0; i < count; ++i) {
                const auto* r = static_cast<Batch::Request*>(entries[i].lpOverlapped);
                DWORD bytes = 0;
                if (!GetOverlappedResult(file_, entries[i].lpOverlapped, &bytes, FALSE)) Fail("E/S de disco");
                if (bytes != r->bytes) throw std::runtime_error("E/S de disco incompleta");
                --r->owner->pending;
            }
        }
        batch.requests.clear();
    }

private:
    HANDLE file_ = INVALID_HANDLE_VALUE;
    HANDLE port_ = nullptr;

    [[noreturn]] static void Fail(const char* what) {
        Check(HRESULT_FROM_WIN32(GetLastError()), what);
        throw std::runtime_error(what);
    }

    void Submit(Batch& batch, UINT64 offset, DWORD bytes, uint8_t* data, bool write) {
        Batch::Request& r = batch.requests.emplace_back();
        r.Offset     = static_cast<DWORD>(offset);
        r.OffsetHigh = static_cast<DWORD>(offset >> 32);
        r.owner      = &batch;
        r.bytes      = bytes;
        ++batch.pending;
        const BOOL ok = write ? WriteFile(file_, data, bytes, nullptr, &r) : ReadFile(file_, data, bytes, nullptr, &r);
        if (!ok && GetLastError() != ERROR_IO_PENDING) Fail(write ? "WriteFile" : "ReadFile");
    }
};
