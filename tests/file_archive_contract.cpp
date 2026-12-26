#include "kinoko/archive.hpp"
#include "kinoko/file_io_layout.h"
#include "kinoko/archive_random.h"
#include "kinoko/legacy_string.hpp"
#include "allocation_failure.hpp"
#include <array>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"file/archive line %d: %s\n",__LINE__,#x); return 1; } } while(0)
namespace {
struct TempFile {
    char path[MAX_PATH]{};
    TempFile() { char dir[MAX_PATH]{}; GetTempPathA(MAX_PATH,dir); GetTempFileNameA(dir,"kio",0,path); }
    ~TempFile() { std::printf("Retained archive fixture: %s\n",path); }
};
void word(std::vector<uint8_t>& bytes,uint32_t value) {
    for (int i=0;i<4;++i) bytes.push_back(static_cast<uint8_t>(value>>(8*i)));
}
int64_t file_position(HANDLE file) {
    LARGE_INTEGER move{}, position{};
    return SetFilePointerEx(file,move,&position,FILE_CURRENT) ? position.QuadPart : -1;
}
}
int main() {
    using kinoko::test::allocations_before_failure;
    kinoko_archive_initialize();
    TempFile ordinary, dat, truncated;
    KinokoArchiveReader *writer=nullptr, *plain=nullptr, *reader=nullptr;
    const uint16_t truncated_count=1;
    const uint32_t empty_index=0;
    CHECK(kinoko_writer_open(&writer,truncated.path));
    CHECK(kinoko_writer_write(writer,&truncated_count,sizeof(truncated_count)));
    CHECK(kinoko_writer_write(writer,&empty_index,sizeof(empty_index)));
    kinoko_reader_close(writer); writer=nullptr;
    // 410500 registers an opened DAT before its index is parsed.
    CHECK(!kinoko_archive_mount(truncated.path) && kinoko_archive_count==1);
    kinoko_archive_initialize();
    // A six-byte header must not allocate up to 4 GiB merely to discover that
    // its declared index is absent. Failed mounts still publish their path.
    const uint16_t no_entries=0;
    for (const uint32_t declared_size : std::array<uint32_t,2>{1,UINT32_MAX}) {
        TempFile missing_index;
        CHECK(kinoko_writer_open(&writer,missing_index.path));
        CHECK(kinoko_writer_write(writer,&no_entries,sizeof(no_entries)));
        CHECK(kinoko_writer_write(writer,&declared_size,sizeof(declared_size)));
        kinoko_reader_close(writer); writer=nullptr;
        CHECK(!kinoko_archive_mount(missing_index.path) && kinoko_archive_count==1);
        kinoko_archive_initialize();
    }
    // Count zero and unused trailing index bytes remain valid. The size guard
    // accepts an index ending exactly at EOF, without inventing a count cap.
    TempFile padded_index;
    const uint32_t padding_size=1;
    CHECK(kinoko_writer_open(&writer,padded_index.path));
    CHECK(kinoko_writer_write(writer,&no_entries,sizeof(no_entries)));
    CHECK(kinoko_writer_write(writer,&padding_size,sizeof(padding_size)));
    CHECK(kinoko_writer_write(writer,"x",padding_size));
    kinoko_reader_close(writer); writer=nullptr;
    CHECK(kinoko_archive_mount(padded_index.path) && kinoko_archive_count==1);
    kinoko_archive_initialize();
    CHECK(kinoko_writer_open(&writer,ordinary.path));
    // Reopening this exclusive writer can only succeed if Open closes the old handle.
    CHECK(writer->methods->open_path(writer,ordinary.path));
    CHECK(kinoko_writer_write(writer,"ABCDE",5));
    CHECK(writer->methods->transferred(writer)==5);
    CHECK(kinoko_reader_seek(writer,2,FILE_BEGIN)==2);
    CHECK(kinoko_writer_write(writer,"x",1));
    CHECK(!writer->methods->open_path(writer,"") && !writer->handle);
    kinoko_reader_close(writer); writer=nullptr;
    CHECK(kinoko_reader_open(&plain,ordinary.path));
    CHECK(kinoko_reader_size(plain)==5);
    char bytes[8]{};
    CHECK(kinoko_reader_read(plain,bytes,8) && plain->transferred==5);
    CHECK(std::memcmp(bytes,"ABxDE",5)==0);
    // File ReadFile returns success with zero bytes at EOF; package Read does not.
    CHECK(kinoko_reader_read(plain,bytes,1) && plain->transferred==0);
    CHECK(kinoko_reader_seek(plain,0,FILE_BEGIN)==0);
    // Exercise the recovered string overload via the actual thiscall table.
    KinokoArchiveReader string_reader{&kinoko_file_reader_methods,nullptr,0};
    kinoko::legacy::StringRecord path_record{};
    char *name=ordinary.path; std::memcpy(path_record.characters,&name,sizeof(name));
    path_record.capacity=MAX_PATH; path_record.length=static_cast<uint32_t>(std::strlen(name));
    CHECK(string_reader.methods->open_string(&string_reader,&path_record));
    CHECK(string_reader.methods->size(&string_reader)==5);
    string_reader.methods->destroy(&string_reader,0);
    CHECK(string_reader.handle==nullptr);

    // Guarded forward skips use uint32_t distances. Seeking past EOF does not
    // extend this small fixture, and must not turn a high bit into a rewind.
    for (const uint32_t distance : std::array<uint32_t,3>{0x7fffffffu,0x80000000u,UINT32_MAX}) {
        CHECK(kinoko_reader_seek(plain,0,FILE_BEGIN)==0);
        CHECK(kinoko_reader_seek_relative(plain,distance));
        CHECK(file_position(plain->handle)==distance);
    }
    CHECK(kinoko_reader_seek(plain,0,FILE_BEGIN)==0);

    const std::string entry="data/fixture.bin";
    constexpr uint32_t offset=96, length=5;
    std::vector<uint8_t> index; word(index,offset); word(index,length);
    index.push_back(static_cast<uint8_t>(entry.size()));
    index.insert(index.end(),entry.begin(),entry.end());
    kinoko_decode_archive_index(index.data(),static_cast<uint32_t>(index.size()));
    CHECK(kinoko_writer_open(&writer,dat.path));
    uint16_t count=1; uint32_t index_size=static_cast<uint32_t>(index.size());
    CHECK(kinoko_writer_write(writer,&count,2));
    CHECK(kinoko_writer_write(writer,&index_size,4));
    CHECK(kinoko_writer_write(writer,index.data(),index_size));
    CHECK(kinoko_reader_seek(writer,offset,FILE_BEGIN)==offset);
    std::array<uint8_t,length> payload{'H','E','L','L','O'};
    const auto key=static_cast<uint8_t>((offset>>1)|0x23);
    for(auto& c:payload) c^=key;
    CHECK(kinoko_writer_write(writer,payload.data(),length));
    kinoko_reader_close(writer); writer=nullptr;
    // Tool callers can remount a path borrowed from the store itself.
    kinoko::AssetStore store;
    std::string error;
    CHECK(store.mount(dat.path,error));
    CHECK(store.mount(store.archives().front().summary().path,error));
    const auto latest=store.find(entry);
    CHECK(store.archive_count()==2 && store.entry_count()==1 && latest && latest->archive_index==1);
    kinoko::DatArchive archive;
    CHECK(archive.open(dat.path,0,error));
    CHECK(archive.open(archive.summary().path,1,error));
    CHECK(archive.entries().size()==1 && archive.entries().front().archive_index==1 &&
          archive.entries().front().path==entry);

    // Exercise both path registration and later index allocations. An opened
    // archive remains registered after a failure once its path is published.
    bool failed_after_registration=false, mounted=false;
    for (int fail=0; fail<32 && !mounted; ++fail) {
        kinoko_archive_initialize();
        allocations_before_failure=fail;
        mounted=kinoko_archive_mount(dat.path)!=0;
        allocations_before_failure=-1;
        if (!mounted && kinoko_archive_count==1) failed_after_registration=true;
    }
    CHECK(failed_after_registration && mounted && kinoko_archive_count==1);
    allocations_before_failure=0;
    CHECK(!kinoko_archive_insert(entry.c_str(),0,0,1) && allocations_before_failure==-1);
    // An existing ordinary stream stays ordinary after a DAT is mounted.
    CHECK(kinoko_reader_read_exact(plain,bytes,5) && std::memcmp(bytes,"ABxDE",5)==0);
    kinoko_reader_close(plain); plain=nullptr;
    allocations_before_failure=0;
    CHECK(!kinoko_reader_open(&reader,entry.c_str()) && !reader && allocations_before_failure==-1);
    CHECK(kinoko_reader_open(&reader,"./DATA\\fixture.bin"));
    CHECK(kinoko_reader_size(reader)==length);
    auto* package=reinterpret_cast<KinokoPackageReader*>(reader);
    CHECK(package->entry_offset==offset && package->read_position==offset && package->xor_key==key);
    kinoko_archive_count=0;
    CHECK(kinoko_reader_read_exact(reader,bytes,2) && std::memcmp(bytes,"HE",2)==0);
    CHECK(!kinoko_reader_read_exact(reader,bytes,4) && package->read_position==offset+2);
    CHECK(kinoko_reader_seek_relative(reader,1));
    CHECK(kinoko_reader_read_exact(reader,bytes,2) && std::memcmp(bytes,"LO",2)==0);
    CHECK(!kinoko_reader_seek_relative(reader,1));
    // Explicitly pin the original virtual seek quirk; guarded loader skips above
    // remain absolute. FILE_END subtracts distance instead of adding it.
    CHECK(kinoko_reader_seek(reader,1,FILE_END)==4 && package->read_position==4);
    CHECK(SetFilePointer(reader->handle,0,nullptr,FILE_CURRENT)==offset+4);
    CHECK(kinoko_reader_seek(reader,2,FILE_BEGIN)==2);
    CHECK(SetFilePointer(reader->handle,0,nullptr,FILE_CURRENT)==offset+2);
    CHECK(kinoko_reader_seek(reader,1,FILE_CURRENT)==3);
    CHECK(package->read_position==3);
    kinoko_archive_count=1;
    CHECK(kinoko_reader_open(&reader,"data/fixture.bin"));
    CHECK(kinoko_reader_read(reader,bytes,8) && reader->transferred==5);
    CHECK(std::memcmp(bytes,"HELLO",5)==0);
    CHECK(!kinoko_reader_read(reader,bytes,1));
    CHECK(!kinoko_reader_open(&reader,"data/missing.bin") && reader==nullptr);
    // Exercise unsigned DAT offsets without allocating or writing a giant
    // archive: a successful seek beyond this fixture must read EOF, never its
    // header. Archive registration intentionally permits these out-of-file slots.
    for (const uint32_t high_offset : std::array<uint32_t,2>{0x80000000u,UINT32_MAX-length}) {
        CHECK(kinoko_archive_insert("data/high-offset.bin",0,high_offset,length));
        CHECK(kinoko_reader_open(&reader,"data/high-offset.bin"));
        auto* high_package=reinterpret_cast<KinokoPackageReader*>(reader);
        CHECK(high_package->entry_offset==high_offset && high_package->read_position==high_offset);
        CHECK(file_position(reader->handle)==high_offset);
        char sentinel='x';
        CHECK(!kinoko_reader_read(reader,&sentinel,1) && reader->transferred==0 && sentinel=='x');
        CHECK(kinoko_reader_seek_relative(reader,1) && high_package->read_position==high_offset+1u);
        CHECK(file_position(reader->handle)==high_offset+1u);
        CHECK(!kinoko_reader_read_exact(reader,&sentinel,1) && sentinel=='x');
        CHECK(file_position(reader->handle)==high_offset+1u);
    }
    kinoko_reader_close(reader); reader=nullptr;
    kinoko_archive_initialize();
    return 0;
}
