/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#include <infiltratr/filesystem_module_v2.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <dlfcn.h>
#include <sys/random.h>
typedef struct {int fd;uint32_t sector;uint64_t bytes;unsigned writes,flushes,fail_flush;} Media;
static int rd(void *ctx,uint64_t at,void *p,uint32_t n)
{
    Media *m=ctx;
    if(at%m->sector || n%m->sector || n>m->sector || at>m->bytes || n>m->bytes-at)return -1;
    return pread(m->fd,p,n,(off_t)at)==(ssize_t)n?0:-1;
}
static int wr(void *ctx,uint64_t at,const void *p,uint32_t n)
{
    Media *m=ctx;
    if(at%m->sector || n%m->sector || n>m->sector || at>m->bytes || n>m->bytes-at)return -1;
    ++m->writes;
    return pwrite(m->fd,p,n,(off_t)at)==(ssize_t)n?0:-1;
}
static int flush(void *ctx){
    Media *m=ctx;
    return ++m->flushes==m->fail_flush?-1:fsync(m->fd);
}
static void *allocate(void *ctx,size_t n){(void)ctx;return malloc(n);}
static void release(void *ctx,void *p){(void)ctx;free(p);}
static int entropy(void *ctx,void *p,uint32_t n)
{(void)ctx;return getrandom(p,n,0)==(ssize_t)n?0:-1;}
#define CHECK(x) do {if(!(x)){fprintf(stderr,"XFS format line %d: %s\n",__LINE__,#x);goto done;}}while(0)
int main(int argc,char **argv)
{
    if(argc!=5)return 2;
    void *lib=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);
    if(!lib){fprintf(stderr,"%s\n",dlerror());return 2;}
    IfsFsModuleApiEntryV2 get=NULL;
    void *symbol=dlsym(lib,IFS_FS_COMMON_EXPORT_V2);
    if(!symbol || sizeof(get)!=sizeof(symbol))return 2;
    memcpy(&get,&symbol,sizeof(get));
    const IfsFsModuleApiV2 *api=get();
    if(!ifs_fs_api_v2_valid(api,"xfs4"))return 2;
    const IfsFsCoreOpsV2 *core=(const void*)ifs_fs_group_v2(api,IFS_FS_GROUP_CORE);
    const IfsFsVolumeOpsV2 *vol=(const void*)ifs_fs_group_v2(api,IFS_FS_GROUP_VOLUME);
    if(!core || !vol || !vol->format)return 2;
    Media m={.sector=(uint32_t)strtoul(argv[4],NULL,10),.bytes=512ull*1024u*1024u};
    uint32_t variant=(uint32_t)strtoul(argv[3],NULL,10);
    m.fd=open(argv[2],O_CREAT|O_EXCL|O_NOFOLLOW|O_RDWR,0600);
    if(m.fd<0)return 2;
    int result=1;
    CHECK(ftruncate(m.fd,(off_t)m.bytes)==0);
    const IfsFsFormatProfileOpsV2 *profiles=(const void *)ifs_fs_group_v2(
        api,IFS_FS_GROUP_FORMAT_PROFILE);
    IfsFsFormatProfileV2 profile={.structure_bytes=sizeof(profile)-1u};
    CHECK(profiles && profiles->get_default);
    CHECK(profiles->get_default(NULL)==IFS_FS_INVALID);
    CHECK(profiles->get_default(&profile)==IFS_FS_INVALID);
    profile.structure_bytes=sizeof(profile);
    CHECK(profiles->get_default(&profile)==IFS_FS_OK);
    CHECK(ifs_fs_format_profile_v2_valid(&profile));
    CHECK(profile.format_variant==4u && profile.probe_variant==4u &&
          profile.exact_block_bytes==4096u && profile.minimum_bytes<=m.bytes &&
          profile.maximum_bytes>=m.bytes && profile.layout==IFS_FS_LAYOUT_MULTI_EXTENT);
    CHECK(profile.flags==(IFS_FS_FORMAT_ACCEPTS_LABEL|IFS_FS_FORMAT_REQUIRE_CHECK) && !m.writes);
    IfsFsHostRuntimeV2 h={
        .abi_version=IFS_FS_HOST_ABI_V2,.structure_bytes=sizeof(h),
        .capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE,
        .volume_bytes=m.bytes,.logical_sector_bytes=m.sector,
        .physical_sector_bytes=m.sector,.maximum_transfer_bytes=m.sector,
        .context=&m,.read_at=rd,.write_at=wr,.flush=flush,
        .allocate=allocate,.release=release,.random_bytes=entropy
    },ro=h;
    ro.capabilities=IFS_FS_HOST_READ_ONLY;ro.write_at=NULL;ro.flush=NULL;
    CHECK(vol->format(&ro,variant,"NativeXFS",0u)==IFS_FS_ACCESS);
    CHECK(vol->format(&h,5u,"NativeXFS",0u)==IFS_FS_UNSUPPORTED);
    CHECK(vol->format(&h,variant,"Invalid/Name",0u)==IFS_FS_INVALID);
    CHECK(!m.writes);
    CHECK(vol->format(&h,variant,"NativeXFS",0u)==IFS_FS_OK);
    uint32_t detected=0;void *mount=NULL;
    IfsFsVolumeInfoV2 info={.structure_bytes=sizeof(info)};
    char name[128];
    IfsFsEntryV2 entry={.structure_bytes=sizeof(entry),.name=name,.name_capacity=sizeof(name)};
    CHECK(core->probe(&ro,&detected)==IFS_FS_OK && detected==variant);
    CHECK(core->mount(&ro,&mount,&info)==IFS_FS_OK && mount);
    CHECK(info.variant==variant && info.total_bytes==m.bytes &&
          info.free_bytes==m.bytes-(16384u+40u)*4096u);
    char label[13],tiny[2]={'X','X'};
    uint32_t label_bytes=0;
    CHECK(vol->label && !vol->set_label &&
          vol->label(mount,label,sizeof(label),&label_bytes)==IFS_FS_OK &&
          label_bytes==9u && !strcmp(label,"NativeXFS"));
    CHECK(vol->label(mount,tiny,sizeof(tiny),&label_bytes)==IFS_FS_NO_SPACE &&
          !label_bytes && tiny[0]=='X' && tiny[1]=='X');
    const IfsFsAllocationOpsV2 *allocation=(const void*)ifs_fs_group_v2(api,IFS_FS_GROUP_ALLOCATION);
    CHECK(allocation && allocation->map);
    uint64_t at=0u,unknown=0u,free_bytes=0u,reserved=0u,used=0u;
    for(;;) {
        IfsFsAllocationRangeV2 page[2]={{0}};
        uint32_t written=99u;uint64_t next=at;
        int rc=allocation->map(mount,at,page,2u,&written);
        CHECK(ifs_fs_allocation_page_v2_valid(m.bytes,at,rc,page,2u,written,&next,&unknown));
        if(rc==IFS_FS_END)break;
        for(uint32_t i=0;i<written;++i) {
            if(page[i].state==IFS_FS_SPACE_FREE)free_bytes+=page[i].length;
            if(page[i].state==IFS_FS_SPACE_RESERVED)reserved+=page[i].length;
            if(page[i].state==IFS_FS_SPACE_ALLOCATED)used+=page[i].length;
        }
        CHECK(next>at);at=next;
    }
    /* Four AGFL blocks in each of the four formatter-owned AGs count
     * in sb_fdblocks but must not be advertised as ordinary free space. */
    CHECK(at==m.bytes && !unknown && reserved==16u*4096u &&
          free_bytes==info.free_bytes && used+reserved+free_bytes==m.bytes);
    CHECK(core->stat(mount,"/",&entry)==IFS_FS_OK && entry.type==IFS_FS_ENTRY_DIRECTORY);
    CHECK(core->directory_entry(mount,"/",0u,&entry)==IFS_FS_END);
    CHECK(vol->format(&h,variant,"NativeXFS",0u)==IFS_FS_BUSY);
    CHECK(core->unmount(mount)==IFS_FS_OK);
    h.capabilities=IFS_FS_HOST_EXCLUSIVE;
    CHECK(core->mount(&h,&mount,&info)!=IFS_FS_OK && !mount);
    h.capabilities|=IFS_FS_HOST_DURABLE;
    CHECK(core->mount(&h,&mount,&info)==IFS_FS_OK && mount);
    const IfsFsDefragOpsV2 *defrag=(const void *)ifs_fs_group_v2(api,IFS_FS_GROUP_DEFRAG);
    CHECK(defrag && defrag->recover && defrag->header.capabilities==IFS_FS_DEFRAG_ALL);
    uint8_t values[4097],actual[4097];
    for(size_t i=0;i<sizeof(values);++i)values[i]=(uint8_t)(i*23u+5u);
    CHECK(core->create(mount,"/Alpha",IFS_FS_ENTRY_FILE)==IFS_FS_OK);
    CHECK(core->create(mount,"/Alpha",IFS_FS_ENTRY_FILE)==IFS_FS_EXISTS);
    CHECK(core->create(mount,"/Beta",IFS_FS_ENTRY_FILE)==IFS_FS_OK);
    CHECK(core->write(mount,"/Alpha",0,values,4096)==IFS_FS_OK);
    CHECK(core->write(mount,"/Beta",0,values,511)==IFS_FS_OK);
    CHECK(core->create(mount,"/Gamma",IFS_FS_ENTRY_FILE)==IFS_FS_OK);
    CHECK(core->write(mount,"/Gamma",0,values+1,512)==IFS_FS_OK);
    CHECK(core->write(mount,"/Alpha",4096,values+4096,1)==IFS_FS_OK);
    void *plan=NULL;
    uint64_t moved=0,errors=1;
    CHECK(defrag->plan(mount,"/",0,&plan)==IFS_FS_OK);
    /* Change a byte in the otherwise empty internal log. No write to the
     * filesystem may be made by a plan relying on prior clean metadata. */
    off_t logtail=(off_t)(m.bytes/2+20*4096);
    uint8_t original=0,changed=1;
    CHECK(pread(m.fd,&original,1,logtail)==1 && !original);
    CHECK(pwrite(m.fd,&changed,1,logtail)==1);
    unsigned snapshot=m.writes;
    CHECK(defrag->execute(mount,plan,&moved)==IFS_FS_UNSUPPORTED && !moved);
    CHECK(snapshot==m.writes && pwrite(m.fd,&original,1,logtail)==1);
    defrag->release_plan(mount,plan);
    for(unsigned pass=0;pass<3u;++pass){
        CHECK(defrag->plan(mount,"/",pass?10u:0u,&plan)==IFS_FS_OK && plan);
        CHECK(core->write(mount,"/Alpha",9,values,1)==IFS_FS_BUSY);
        if(!pass && getenv("IFS_TEST_INTERRUPT")){
            /* Stop with durable replacement inodes and the old free-space
             * trees. No ordinary access, read-only mount or repair with a
             * damaged tree is permitted. */
            m.fail_flush=m.flushes+3u;
            CHECK(defrag->execute(mount,plan,&moved)==IFS_FS_IO_ERROR);
            defrag->release_plan(mount,plan);
            CHECK(core->unmount(mount)==IFS_FS_IO_ERROR);
            unsigned writes=m.writes;
            uint8_t before,after;
            CHECK(pread(m.fd,&before,1,4096+16)==1);
            after=before^1u;
            CHECK(pwrite(m.fd,&after,1,4096+16)==1);
            CHECK(core->mount(&h,&mount,&info)!=IFS_FS_OK && !mount);
            CHECK(pwrite(m.fd,&before,1,4096+16)==1);
            CHECK(core->mount(&ro,&mount,&info)!=IFS_FS_OK && !mount);
            CHECK(core->mount(&h,&mount,&info)==IFS_FS_OK && mount);
            CHECK(core->read(mount,"/Alpha",0,actual,sizeof(actual))!=IFS_FS_OK);
            uint64_t repaired=0;
            CHECK(defrag->recover(mount,1,&repaired)==IFS_FS_INVALID);
            CHECK(m.writes==writes);
            CHECK(defrag->recover(mount,0,&repaired)==IFS_FS_OK && repaired==1);
            writes=m.writes;
            CHECK(defrag->recover(mount,0,&repaired)==IFS_FS_OK && !repaired && writes==m.writes);
            CHECK(core->read(mount,"/Alpha",0,actual,sizeof(actual))==IFS_FS_OK);
            CHECK(!memcmp(values,actual,sizeof(values)));
            CHECK(vol->check(mount,0,&errors)==IFS_FS_OK && !errors);
            puts("XFS interrupted relocation, damaged index refusal and idempotent repair PASS");
            continue;
        }
        CHECK(defrag->execute(mount,plan,&moved)==IFS_FS_OK);
        CHECK(!pass?moved==sizeof(values):pass==1?moved>0u:moved==0u);
        CHECK(defrag->verify(mount,plan)==IFS_FS_OK);
        defrag->release_plan(mount,plan);
        CHECK(defrag->execute(mount,plan,&moved)==IFS_FS_INVALID);
    }
    /* Unlink the middle entry. Gamma must keep its entire disk inode
     * even when the lower-numbered hole is subsequently reused. */
    uint8_t survivor[512],after_reuse[512],bitmap[8];
    const off_t gamma_at=69*512;
    const off_t free_at=3*4096+24;
    CHECK(pread(m.fd,survivor,sizeof(survivor),gamma_at)==512);
    CHECK(core->remove(mount,"/Beta")==IFS_FS_OK);
    CHECK(pread(m.fd,bitmap,8,free_at)==8 && bitmap[7]==0xd0u);
    CHECK(pread(m.fd,after_reuse,512,gamma_at)==512 && !memcmp(survivor,after_reuse,512));
    CHECK(core->unmount(mount)==IFS_FS_OK);
    CHECK(core->mount(&h,&mount,&info)==IFS_FS_OK);
    CHECK(core->stat(mount,"/Beta",&entry)==IFS_FS_NOT_FOUND);
    CHECK(core->read(mount,"/Gamma",0,actual,512)==IFS_FS_OK && !memcmp(values+1,actual,512));
    CHECK(core->create(mount,"/Beta",IFS_FS_ENTRY_FILE)==IFS_FS_OK);
    CHECK(core->write(mount,"/Beta",0,values,511)==IFS_FS_OK);
    CHECK(pread(m.fd,bitmap,8,free_at)==8 && bitmap[7]==0xc0u);
    CHECK(pread(m.fd,after_reuse,512,gamma_at)==512 && !memcmp(survivor,after_reuse,512));
    CHECK(core->rename(mount,"/Gamma","/Survivor")==IFS_FS_OK);
    CHECK(core->read(mount,"/Survivor",0,actual,512)==IFS_FS_OK && !memcmp(values+1,actual,512));
    CHECK(core->rename(mount,"/Survivor","/Gamma")==IFS_FS_OK);
    CHECK(defrag->plan(mount,"/Gamma",0,&plan)==IFS_FS_OK && plan);
    CHECK(defrag->execute(mount,plan,&moved)==IFS_FS_OK);
    CHECK(defrag->verify(mount,plan)==IFS_FS_OK);
    defrag->release_plan(mount,plan);
    puts("XFS stable inode identity, free bitmap and non-sequential reuse PASS");
    CHECK(vol->check(mount,0,&errors)==IFS_FS_OK && !errors);
    CHECK(core->unmount(mount)==IFS_FS_OK);
    CHECK(core->mount(&ro,&mount,&info)==IFS_FS_OK);
    CHECK(core->create(mount,"/Gamma",IFS_FS_ENTRY_FILE)==IFS_FS_ACCESS);
    CHECK(core->read(mount,"/Alpha",0,actual,sizeof(actual))==IFS_FS_OK);
    CHECK(!memcmp(values,actual,sizeof(values)));
    CHECK(core->read(mount,"/Beta",0,actual,511)==IFS_FS_OK && !memcmp(values,actual,511));
    CHECK(core->unmount(mount)==IFS_FS_OK);
    if(getenv("IFS_TEST_INTERRUPT")) {
        CHECK(core->mount(&h,&mount,&info)==IFS_FS_OK);
        /* Stop on the dirty-marker barrier. Neither further mutation nor
         * another writable mount may proceed on this disposable image. */
        m.fail_flush=m.flushes+2u;
        CHECK(core->create(mount,"/Interrupted",IFS_FS_ENTRY_FILE)==IFS_FS_IO_ERROR);
        unsigned frozen=m.writes;
        CHECK(core->write(mount,"/Beta",0,values,1)==IFS_FS_IO_ERROR);
        CHECK(core->unmount(mount)==IFS_FS_IO_ERROR);
        CHECK(core->mount(&h,&mount,&info)!=IFS_FS_OK && !mount);
        CHECK(frozen==m.writes);
        puts("XFS failed metadata barrier and write refusal PASS");
    }
    puts("XFS v4 native format, root and allocation summary PASS");
    result=0;
done:
    close(m.fd);dlclose(lib);
    if(result)unlink(argv[2]);
    return result;
}
