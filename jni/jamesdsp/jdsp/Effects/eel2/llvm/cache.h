#pragma once
#include <llvm/ExecutionEngine/ObjectCache.h>
#include <llvm/Support/SHA256.h>
#include <llvm/ADT/StringExtras.h>
#include <algorithm>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

// Cache only relocatable objects. Binding addresses and VM state stay in the process.
class EelObjectCache final : public llvm::ObjectCache {
    std::string path;
    std::unique_ptr<llvm::MemoryBuffer> object;
    static constexpr size_t budget = 32 * 1024 * 1024;

    static std::string directory() {
#ifdef __ANDROID__
        return "/data/vendor/audio/jamesdsp-eel";
#else
        if (auto *dir = std::getenv("JDSP_EEL_CACHE_DIR")) return dir;
        if (auto *home = std::getenv("HOME")) return std::string(home) + "/.cache/jamesdsp-eel";
        return {};
#endif
    }

    static std::string digest(llvm::StringRef key, llvm::StringRef data) {
        llvm::SHA256 hash;
        hash.update(key);
        hash.update(data);
        const auto bytes = hash.final();
        return {reinterpret_cast<const char *>(bytes.data()), bytes.size()};
    }

    static void trim(const std::string &dir) {
        DIR *entries = opendir(dir.c_str());
        if (!entries) return;
        struct File { std::string path; time_t time; size_t length; };
        std::vector<File> files;
        size_t total = 0;
        while (auto *e = readdir(entries)) {
            llvm::StringRef name(e->d_name);
            if (name.size() != 66 || !name.ends_with(".o")) continue;
            std::string file = dir + "/" + name.str();
            struct stat st;
            if (lstat(file.c_str(), &st) || !S_ISREG(st.st_mode)) continue;
            files.push_back({file, st.st_mtime, static_cast<size_t>(st.st_size)});
            total += st.st_size;
        }
        closedir(entries);
        if (total <= budget) return;
        std::sort(files.begin(), files.end(), [](const File &a, const File &b) { return a.time < b.time; });
        for (auto &file : files) {
            if (!unlink(file.path.c_str())) total -= file.length;
            if (total <= budget) break;
        }
    }

public:
    EelObjectCache(llvm::Module &module, llvm::StringRef cpu, const std::vector<std::string> &features,
                   llvm::StringRef source, int flags,
                   const std::vector<std::string> &slots) {
        auto dir = directory();
        if (dir.empty() || (mkdir(dir.c_str(), 0700) && errno != EEXIST)) {
            JIT_TRACE("cache mkdir: %s", strerror(errno));
            return;
        }
        struct stat st;
        if (lstat(dir.c_str(), &st) || !S_ISDIR(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 0077)) {
            JIT_TRACE("cache directory unavailable or not private");
            return;
        }

        llvm::SHA256 hash;
        auto field = [&](llvm::StringRef value) { hash.update(value); hash.update(llvm::StringRef("\0", 1)); };
        field("eel-v3-Ofast");
        field(LLVM_VERSION_STRING);
        field(builtinDigest);
        field(module.getTargetTriple().str());
        field(cpu);
        for (const auto &feature : features) field(feature);
        field(source);
        field(std::to_string(flags));
        for (const auto &slot : slots) field(slot);
        llvm::SmallVector<char, 0> ir;
        llvm::raw_svector_ostream stream(ir);
        llvm::WriteBitcodeToFile(module, stream);
        hash.update(llvm::StringRef(ir.data(), ir.size()));
        path = dir + "/" + llvm::toHex(hash.final(), true) + ".o";

        if (lstat(path.c_str(), &st) || !S_ISREG(st.st_mode) || st.st_size <= 32 || st.st_size > (off_t)budget) return;
        auto file = llvm::MemoryBuffer::getFile(path, false, false, true);
        if (!file) return;
        auto bytes = (*file)->getBuffer();
        if (bytes.size() <= 32) return;
        auto elf = bytes.drop_back(32);
        if (bytes.take_back(32) == digest(path, elf)) object = llvm::MemoryBuffer::getMemBufferCopy(elf);
    }

    bool hit() const { return bool(object); }
    std::unique_ptr<llvm::MemoryBuffer> getObject(const llvm::Module *) override {
        return std::move(object);
    }

    void notifyObjectCompiled(const llvm::Module *, llvm::MemoryBufferRef buffer) override {
        auto elf = buffer.getBuffer();
        if (path.empty() || elf.size() + 32 > budget) return;
        object = llvm::MemoryBuffer::getMemBufferCopy(elf);
    }

    // MCJIT notifies us before relocation. Persist only a successfully linked entry.
    void commit() {
        if (!object) return;
        auto elf = object->getBuffer();
        auto tmp = path + ".XXXXXX";
        int fd = mkstemp(tmp.data());
        if (fd < 0) { JIT_TRACE("cache create: %s", strerror(errno)); return; }
        llvm::raw_fd_ostream out(fd, true);
        out << elf << digest(path, elf);
        out.close();
        if (out.has_error() || rename(tmp.c_str(), path.c_str())) {
            out.clear_error();
            unlink(tmp.c_str());
            return;
        }
        JIT_TRACE("cache stored bytes=%zu", elf.size());
        trim(directory());
    }
};
