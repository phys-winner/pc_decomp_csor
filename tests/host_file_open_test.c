#define _GNU_SOURCE
/* Exercise shipped path/open code with real Linux files; no device required. */
#ifdef __ANDROID__
#define TEST_TMP "/data/local/tmp"
#else
#define TEST_TMP "/tmp"
#endif
#define main read_regression_main
#include "host_file_read_test.c"
#undef main
#undef CHECK
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL open:%d: %s\n",__LINE__,#x); exit(1); } } while (0)

int void_verbose;
int void_obb_read(const char *p, void **d, size_t *n) { (void)p;(void)d;(void)n;return -1; }
char *void_astr_utf8(uint32_t va) { return strdup((const char *)GPTR(va)); }
char *void_wstr_utf8(uint32_t va) { (void)va; return NULL; }
uint32_t void_utf8_to_ga(const char *s,uint32_t out,uint32_t cap) {
    if (cap) { strncpy((char *)GPTR(out),s,cap);((char *)GPTR(out))[cap-1]=0; }
    return out;
}
uint32_t void_utf8_to_gw(const char *s,uint32_t out,uint32_t cap) { (void)s;(void)cap;return out; }

/* No archive mounted, except in fix_layer_test. */
static zm_entry layer_entry;
int void_obb_stat(const char *p, struct stat *s) { (void)p;(void)s;return -1; }
int void_obb_list(const char *p,unsigned i,char *n,size_t c,int *d,struct stat *s) { (void)p;(void)i;(void)n;(void)c;(void)d;(void)s;return 1; }
int void_obb_lookup(const char *p,obb_file *o) { (void)p;(void)o;return -1; }
/* config.cfg is always in the archive. fNN.cfg: bit 2 of NN puts the Russian file into the archive (3 bytes), bit 5 the English one (6 bytes). */
const zm_entry *zm_find(const zm_mount *m,const char *p) {
    const char *f=m?strrchr(p,'\\'):NULL;unsigned n=0;
    if (f&&!strcasecmp(f,"\\config.cfg")) { layer_entry=(zm_entry){.size=6};return &layer_entry; }
    if (!f||sscanf(f,"\\f%u.cfg",&n)!=1) return NULL;
    int ru=strcasestr(p,"\\RU\\")!=NULL;
    if (!(n&(ru?4u:32u))) return NULL;
    layer_entry=(zm_entry){.size=ru?3:6};return &layer_entry;
}
int zm_list(const zm_mount *m,const char *p,int (*v)(const zm_entry *,void *),void *u) { (void)m;(void)p;(void)v;(void)u;return 0; }
int zm_fd(const zm_mount *m) { (void)m;return -1; }
long long zm_pread(const zm_mount *m,const zm_entry *e,void *b,size_t n,uint64_t a) { (void)m;(void)e;(void)a;memset(b,0,n);return (long long)n; }
void_object *void_object_new(int kind,size_t n) { objects[0]=(void_object){.kind=kind,.data=calloc(1,n)};CHECK(objects[0].data);return &objects[0]; }
uint32_t void_handle_new(void_object *o) { CHECK(o==&objects[0]);return 1; }
static void close_test(uint32_t h) { CHECK(h==1);objects[0].destroy(&objects[0]);free(objects[0].data);objects[0].data=NULL; }
static void touch(const char *path) { int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC,0664);CHECK(fd>=0);CHECK(write(fd,"asset",5)==5);CHECK(!close(fd)); }
static void resolved(const char *rest,int expected,const char *suffix) {
    char path[2048];int parent=0;
    CHECK(resolve_below(path,sizeof path,game_root,rest,&parent,NULL,0)==expected);
    if (suffix) CHECK(strlen(path)>=strlen(suffix)&&!strcmp(path+strlen(path)-strlen(suffix),suffix));
}
static void *resolve_thread(void *arg) {
    (void)arg;
    for (int i=0;i<10000;i++) {
        resolved("data\\textures\\asset.dds",1,"/Data/Textures/Asset.DDS");
        resolved("data\\textures\\absent.xml",0,NULL);
    }
    return NULL;
}
static void file_order_test(const char *root) {
    static const char *const names[] = {"snow", "Frost", "burnt_a", "BurntB", "_x"};
    static const char *const expected[] = {".", "..", "BurntB", "burnt_a", "Frost", "snow", "_x"};
    char dir[2048], path[2048];
    snprintf(dir,sizeof dir,"%s/Order",root);CHECK(!mkdir(dir,0775));
    for (unsigned i=0;i<sizeof names/sizeof *names;i++) {
        snprintf(path,sizeof path,"%s/%s",dir,names[i]);touch(path);
    }
    strcpy(GPTR(0x4000),"C:\\Games\\Cryostasis\\Order\\*.*");
    ARG(0)=0x4000;ARG(1)=0x5000;
    uint32_t handle=FindFirstFileA_impl();CHECK(handle!=WIN_INVALID_HANDLE);
    for (unsigned i=0;i<sizeof expected/sizeof *expected;i++) {
        if (i) { ARG(0)=handle;ARG(1)=0x5000;CHECK(FindNextFileA_impl()); }
        CHECK(!strcmp((const char *)GPTR(0x5000+44),expected[i]));
    }
    ARG(0)=handle;ARG(1)=0x5000;CHECK(!FindNextFileA_impl());
    void_object *object=void_handle_get(handle,VOID_OBJ_FIND);CHECK(object&&object->destroy);
    object->destroy(object);free(object->data);object->data=NULL;
    for (unsigned i=0;i<sizeof names/sizeof *names;i++) {
        snprintf(path,sizeof path,"%s/%s",dir,names[i]);CHECK(!unlink(path));
    }
    CHECK(!rmdir(dir));
    puts("PASS FindFirstFileA/FindNextFileA NTFS order, including dots and underscore");
}
/* WSL1 has no memfd; preserve anonymous seekable-file semantics for the PC test. */
static long potato_test_memfd(long number, const char *name, unsigned flags) {
    (void)number; (void)name; (void)flags;
    char path[] = TEST_TMP "/cryo-potato-view-XXXXXX";
    int fd = mkstemp(path); if (fd >= 0) unlink(path); return fd;
}
#define syscall potato_test_memfd
int void_cryo_aspect_fix_enabled(void) { return 0; }
void void_cryo_canvas_dimensions(int *width, int *height)
{
    *width = 1024;
    *height = 768;
}
#include "../android/host/cryo_config.c"
#undef syscall
static void potato_config_test(const char *root) {
    char host[2048], temp[2048];
    const char *guest = "C:\\Games\\Cryostasis\\config.cfg";
    const char *tmp = "C:\\Games\\Cryostasis\\config.tmp";
    const char *moved = "C:\\Games\\Cryostasis\\config.old";
    snprintf(host, sizeof host, "%s/config.cfg", root);
    snprintf(temp, sizeof temp, "%s/config.tmp", root);
    touch(host); touch(temp);
    setenv("CRYO_POTATO", "1", 1);
    /* Simulate a fresh launch before each ON/OFF fixture; no users active. */
    potato_once = (pthread_once_t)PTHREAD_ONCE_INIT;
    for (unsigned d = CREATE_NEW_; d <= TRUNCATE_EXISTING_; ++d) {
        uint32_t error = 0;
        uint32_t h = create_file(guest, GENERIC_WRITE_, d, FILE_FLAG_DELETE_ON_CLOSE_, &error);
        CHECK(h != WIN_INVALID_HANDLE && !error);
        CHECK(write(file_get(h)->fd, "changed", 7) == 7);
        close_test(h);
    }
    CHECK(delete_file(guest));
    CHECK(move_file(guest, moved)); CHECK(move_file(tmp, guest));
    CHECK(move_file_ex(tmp, guest, 1)); CHECK(move_file_ex(guest, moved, 1));
    CHECK(copy_file(tmp, guest, 0));
    size_t n = 0; char *bytes = read_capped(host, &n);
    CHECK(bytes && n == 5 && !memcmp(bytes, "asset", 5)); free(bytes);
    /* A read handle with no write access must not truncate the real config. */
    uint32_t error = 0, h = create_file(guest, GENERIC_READ_, TRUNCATE_EXISTING_, 0, &error);
    CHECK(h != WIN_INVALID_HANDLE && !error); close_test(h);
    bytes = read_capped(host, &n); CHECK(bytes && n == 5 && !memcmp(bytes,"asset",5)); free(bytes);
    setenv("CRYO_POTATO", "0", 1);
    potato_once = (pthread_once_t)PTHREAD_ONCE_INIT;
    CHECK(!cryo_potato_block(host, "DeleteFile"));
    h = create_file(guest, GENERIC_WRITE_, CREATE_ALWAYS_, 0, &error);
    CHECK(h != WIN_INVALID_HANDLE && (error == 0 || error == ERROR_ALREADY_EXISTS_)); close_test(h);
    struct stat st; CHECK(!stat(host, &st) && st.st_size == 0);
    CHECK(delete_file(guest)); CHECK(access(host, F_OK) != 0);
    CHECK(move_file_ex(tmp, guest, 1)); CHECK(!access(host, F_OK));
    CHECK(delete_file(guest)); unsetenv("CRYO_POTATO");
    puts("PASS potato config CreateFile/write/delete/MoveFile/MoveFileEx/CopyFile isolation and OFF mutations");
}
#define LOG_PATH "C:\\Games\\Cryostasis\\render.log"
/* One line the way MSVC fopen("a") writes it: open, seek to the end, write, close. */
static uint32_t log_open(uint32_t disposition,uint32_t expected) {
    uint32_t error=77,h=create_file(LOG_PATH,GENERIC_WRITE_,disposition,0,&error);
    CHECK(h!=WIN_INVALID_HANDLE);CHECK(error==expected);return h;
}
static void log_write(const char *text) {
    CHECK(file_seek(file_get(1),0,SEEK_END)>=0);
    strcpy(GPTR(0x4000),text);
    ARG(0)=1;ARG(1)=0x4000;ARG(2)=(uint32_t)strlen(text);ARG(3)=0x5000;ARG(4)=0;
    CHECK(WriteFile_impl()==1&&MEM32(0x5000)==strlen(text));
}
static void log_is(const char *host,const char *text) {
    char got[256];logq_drain(&kept_logs[0].queue);int fd=open(host,O_RDONLY);CHECK(fd>=0);
    ssize_t n=read(fd,got,sizeof got-1);CHECK(n>=0);got[n]=0;close(fd);CHECK(!strcmp(got,text));
}
static void kept_log_test(const char *root) {
    char host[2048],dir[2048];
    snprintf(dir,sizeof dir,"%s/userdata/Game",root);mkdirs(dir);
    snprintf(host,sizeof host,"%s/render.log",dir);
    pthread_once(&file_options_once,file_options_init);
    file_options.redirect=1;
    close_test(log_open(CREATE_ALWAYS_,0));CHECK(kept_logs[0].fd<0);
    log_open(OPEN_ALWAYS_,ERROR_ALREADY_EXISTS_);log_write("one\n");close_test(1);
    int fd=kept_logs[0].fd;CHECK(fd>=0&&!kept_logs[0].busy);log_is(host,"one\n");
    uint64_t epoch=read_epoch;
    log_open(OPEN_ALWAYS_,ERROR_ALREADY_EXISTS_);CHECK(file_get(1)->fd==fd&&kept_logs[0].busy);
    CHECK(file_seek(file_get(1),0,SEEK_CUR)==0);log_write("two\n");log_is(host,"one\ntwo\n");close_test(1);
    log_open(OPEN_ALWAYS_,ERROR_ALREADY_EXISTS_);log_write("three\n");close_test(1);
    log_is(host,"one\ntwo\nthree\n");CHECK(kept_logs[0].fd==fd&&read_epoch==epoch);
    /* A second handle while the first is open gets its own descriptor. */
    log_open(OPEN_ALWAYS_,ERROR_ALREADY_EXISTS_);
    void_object first=objects[0];
    log_open(OPEN_ALWAYS_,ERROR_ALREADY_EXISTS_);CHECK(file_get(1)->fd!=fd&&!file_get(1)->kept_log);
    log_write("four\n");CHECK(read_epoch==epoch+2);close_test(1);
    objects[0]=first;log_write("five\n");close_test(1);
    CHECK(kept_logs[0].fd==fd&&!kept_logs[0].busy);log_is(host,"one\ntwo\nthree\nfour\nfive\n");
    /* Delete, also while a handle is open: the next open makes a new file. */
    CHECK(delete_file(LOG_PATH));CHECK(kept_logs[0].fd<0&&!kept_logs[0].host);CHECK(fcntl(fd,F_GETFD)<0);
    log_open(OPEN_ALWAYS_,0);log_write("new\n");
    fd=kept_logs[0].fd;CHECK(fd>=0);CHECK(delete_file(LOG_PATH));CHECK(kept_logs[0].fd<0&&fcntl(fd,F_GETFD)>=0);
    log_write("lost\n");close_test(1);CHECK(fcntl(fd,F_GETFD)<0);
    log_open(OPEN_ALWAYS_,0);log_write("again\n");close_test(1);log_is(host,"again\n");
    /* Truncate and rename start over; a reader turns the shortcut off. */
    close_test(log_open(CREATE_ALWAYS_,ERROR_ALREADY_EXISTS_));CHECK(kept_logs[0].fd<0);log_is(host,"");
    log_open(OPEN_ALWAYS_,ERROR_ALREADY_EXISTS_);log_write("x\n");close_test(1);CHECK(kept_logs[0].fd>=0);
    CHECK(move_file(LOG_PATH,"C:\\Games\\Cryostasis\\errors.log"));CHECK(kept_logs[0].fd<0);
    log_open(OPEN_ALWAYS_,0);log_write("y\n");close_test(1);log_is(host,"y\n");CHECK(kept_logs[0].fd>=0);
    uint32_t error=0,h=create_file(LOG_PATH,GENERIC_READ_,OPEN_EXISTING_,0,&error);
    CHECK(h!=WIN_INVALID_HANDLE&&!error&&kept_logs[0].fd<0);close_test(h);
    log_open(OPEN_ALWAYS_,ERROR_ALREADY_EXISTS_);CHECK(!file_get(1)->kept_log);close_test(1);CHECK(kept_logs[0].fd<0);
    CHECK(delete_file("C:\\Games\\Cryostasis\\errors.log"));CHECK(delete_file(LOG_PATH));
    /* Many lines through the queue: position, size and a reader never see less than what was written. */
    kept_logs[0].off=0;size_t total=0;struct stat st;static char big[200000],want[200000];
    for(int i=0;i<5000;++i){
        char line[64];int n=snprintf(line,sizeof line,"line %d of the engine\n",i);
        log_open(OPEN_ALWAYS_,i?ERROR_ALREADY_EXISTS_:0);CHECK(file_seek(file_get(1),0,SEEK_END)==(off_t)total);
        log_write(line);memcpy(want+total,line,(size_t)n);total+=(size_t)n;
        CHECK(file_seek(file_get(1),0,SEEK_CUR)==(off_t)total);
        if(i%977==0){CHECK(!file_size(file_get(1),&st)&&st.st_size==(off_t)total);}
        close_test(1);
    }
    CHECK(kept_logs[0].fd>=0&&!kept_logs[0].shared&&total<sizeof want);
    h=create_file(LOG_PATH,GENERIC_READ_,OPEN_EXISTING_,0,&error);CHECK(h!=WIN_INVALID_HANDLE&&kept_logs[0].fd<0);close_test(h);
    fd=open(host,O_RDONLY);CHECK(fd>=0&&read(fd,big,sizeof big)==(ssize_t)total&&!memcmp(big,want,total));close(fd);
    CHECK(delete_file(LOG_PATH));
    /* render.log and errors.log line by line in turn: an own queue each, no line in the wrong file. */
    kept_logs[0].off=kept_logs[1].off=0;
    static const char *const both[2]={LOG_PATH,"C:\\Games\\Cryostasis\\errors.log"};static char text[2][100000];size_t size[2]={0,0};
    for(int i=0;i<4000;++i){
        int k=i%3==2;char line[64];int n=snprintf(line,sizeof line,"%s %d\n",k?"error":"render",i);
        h=create_file(both[k],GENERIC_WRITE_,OPEN_ALWAYS_,0,&error);CHECK(h!=WIN_INVALID_HANDLE&&error==(size[k]?ERROR_ALREADY_EXISTS_:0));
        CHECK(file_get(1)->kept_log==k+1);CHECK(file_seek(file_get(1),0,SEEK_END)==(off_t)size[k]);
        log_write(line);memcpy(text[k]+size[k],line,(size_t)n);size[k]+=(size_t)n;close_test(1);
    }
    /* Read through a separate OS descriptor before a guest open can drain anything.
       The crash handler uses this same bounded flush routine. */
    void_files_log_flush();
    for(int k=0;k<2;++k){
        snprintf(host,sizeof host,"%s/%s",dir,k?"errors.log":"render.log");
        fd=open(host,O_RDONLY);CHECK(fd>=0&&read(fd,big,sizeof big)==(ssize_t)size[k]&&!memcmp(big,text[k],size[k]));close(fd);
        CHECK(kept_logs[k].fd>=0&&!kept_logs[k].shared);
        h=create_file(both[k],GENERIC_WRITE_,OPEN_ALWAYS_,0,&error);
        CHECK(h==1 && file_get(h)->kept_log==k+1);
        ARG(0)=h;
        if(k==0){
            /* A deferred error on errors.log cannot affect render.log. */
            logq *q=&kept_logs[1].queue;
            pthread_mutex_lock(&q->lock); q->error=ENOSPC; pthread_mutex_unlock(&q->lock);
        }else{
            kept_log_sync(file_get(h));
            CHECK(!FlushFileBuffers_impl() && void_get_last_error()==112);
        }
        CHECK(FlushFileBuffers_impl());
        close_test(h);
        h=create_file(both[k],GENERIC_READ_,OPEN_EXISTING_,0,&error);CHECK(h!=WIN_INVALID_HANDLE&&kept_logs[k].fd<0);close_test(h);
        snprintf(host,sizeof host,"%s/%s",dir,k?"errors.log":"render.log");
        fd=open(host,O_RDONLY);CHECK(fd>=0&&read(fd,big,sizeof big)==(ssize_t)size[k]&&!memcmp(big,text[k],size[k]));close(fd);
        CHECK(delete_file(both[k]));
    }
    CHECK(!rmdir(dir));snprintf(dir,sizeof dir,"%s/userdata",root);CHECK(!rmdir(dir));
    file_options.redirect=0;
    puts("PASS render.log and errors.log keep one descriptor each: appends, second handle, delete, truncate, rename, reader, both in turn");
}
/* Every combination of the six places a text file can be in; the size tells which one was read. Order: translation in the layer
 * of fixes, in the folder, in the archive; then the English file in the layer, in the folder, in the archive. English both in the
 * folder and in the archive does not occur (the folder is then only the sidecar) and is left out. */
static void fix_layer_test(const char *root) {
    static const char *const places[] = {"layer/Data/Scripts/text/RU","Data/Scripts/text/RU",NULL,"layer/Data/Scripts/text/EN","Data/Scripts/text/EN",NULL};
    char path[2048],windows[256],command[6000],layer[1024];
    snprintf(layer,sizeof layer,"%s/layer",root);
    for (unsigned place=0;place<6;place++) if (places[place]) {
        snprintf(path,sizeof path,"%s/%s",root,places[place]);mkdirs(path);
        for (unsigned n=0;n<64;n++) if (n&(1u<<place)) {
            snprintf(path,sizeof path,"%s/%s/f%u.cfg",root,places[place],n);
            int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC,0664);CHECK(fd>=0);CHECK(write(fd,"123456",place+1)==(ssize_t)place+1);CHECK(!close(fd));
        }
    }
    snprintf(path,sizeof path,"%s/Data/Scripts",root);listing_forget_parent(path,0);
    const char *language=file_options.text_language;
    void_files_set_overlay(layer);game_zip=(zm_mount *)&layer_entry;file_options.text_language="ru";
    for (int cached=0;cached<2;cached++) for (unsigned n=0;n<64;n++) {
        unsigned want=0;struct stat st;uint32_t error=0;size_t size=0;
        while (want<6&&!(n&(1u<<want))) ++want;
        if (want==4&&(n&32u)) continue;
        snprintf(windows,sizeof windows,"C:\\Games\\Cryostasis\\data\\scripts\\text\\en\\f%u.cfg",n);
        CHECK((stat_guest_path(windows,&st)==0)==(want<6));if (want<6) CHECK(st.st_size==(off_t)want+1);
        uint8_t *data=void_files_read_game(windows+sizeof "C:\\Games\\Cryostasis\\"-1,&size);
        CHECK((data!=NULL)==(want<6));if (data) CHECK(size==want+1);
        free(data);
        uint32_t handle=create_file(windows,GENERIC_READ_,OPEN_EXISTING_,0,&error);
        CHECK((handle!=WIN_INVALID_HANDLE)==(want<6));
        if (want<6) {
            file_t *f=(file_t *)objects[0].data;
            if (want==2||want==5) CHECK(f->packed&&f->packed_size==want+1);
            else CHECK(!f->packed&&(f->blob?f->blob->size==want+1:!fstat(f->fd,&st)&&st.st_size==(off_t)want+1));
            close_test(handle);
        }
    }
    /* The player's config.cfg, written after the game deleted it: no copy of the archive's in front. */
    struct stat written;uint32_t failed=0;int redirect=file_options.redirect;
    file_options.redirect=1;snprintf(path,sizeof path,"%s/Game",data_root);mkdirs(path);
    uint32_t config=create_file("C:\\Games\\Cryostasis\\config.cfg",GENERIC_WRITE_,OPEN_ALWAYS_,0,&failed);
    CHECK(config!=WIN_INVALID_HANDLE&&!fstat(((file_t *)objects[0].data)->fd,&written)&&!written.st_size);close_test(config);
    file_options.redirect=redirect;
    void_files_set_overlay("");game_zip=NULL;file_options.text_language=language;
    snprintf(command,sizeof command,"rm -r '%s' '%s/Data/Scripts' '%s'",layer,root,data_root);CHECK(!system(command));
    puts("PASS fix layer: 63 combinations of layer, folder and archive, Russian before English, twice; config.cfg not mixed with the archive's");
}

#ifndef OPEN_TEST_MAIN
#define OPEN_TEST_MAIN main
#endif
int OPEN_TEST_MAIN(int argc,char **argv) {
    char root[]=TEST_TMP "/cryo-file-open-XXXXXX";CHECK(mkdtemp(root));
    snprintf(game_root,sizeof game_root,"%s",root);
    snprintf(data_root,sizeof data_root,"%s/userdata",root);
    char dir[2048],asset[2048],other[2048],save[2048];
    unsigned char *guest=mmap((void *)(uintptr_t)VOID_GUEST_BASE,2000000,
        PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0);
    CHECK(guest!=(unsigned char *)MAP_FAILED);
    g_mem_base=(ptrdiff_t)guest;g_esp=0x100;
    snprintf(dir,sizeof dir,"%s/Data/Textures",root);mkdirs(dir);
    snprintf(asset,sizeof asset,"%s/Asset.DDS",dir);touch(asset);
    snprintf(save,sizeof save,"%s/Data/Save",root);mkdirs(save);
    /* Initialize just the mount: void_files_init would require the ZIP adapter. */
    mount_count=1;mounts[0].win="C:\\Games\\Cryostasis";strcpy(mounts[0].host,root);
    file_order_test(root);
    potato_config_test(root);
    kept_log_test(root);
    file_options_once = (pthread_once_t)PTHREAD_ONCE_INIT;
    if (argc>1) {
        if (!strcmp(argv[1],"off")) setenv("CRYO_OPEN_CACHE","0",1);
        else setenv("CRYO_OPEN_CACHE","1",1);
        for (int i=0;i<10000;i++) {
            uint32_t error=0;
            uint32_t h=create_file("C:\\Games\\Cryostasis\\data\\textures\\asset.dds",GENERIC_READ_,OPEN_EXISTING_,0,&error);
            CHECK(h!=WIN_INVALID_HANDLE&&!error);close_test(h);
            h=create_file("C:\\Games\\Cryostasis\\data\\textures\\absent.xml",GENERIC_READ_,OPEN_EXISTING_,0,&error);
            CHECK(h==WIN_INVALID_HANDLE&&error==ERROR_FILE_NOT_FOUND_);
        }
        puts("PASS 10000 successful + 10000 missing CreateFile calls");
    } else {
        setenv("CRYO_OPEN_CACHE","1",1);
        /* Independent pristine caches ensure rename/delete invalidate cached
         * hits and negatives, rather than only testing an already-written dir. */
        char modeldir[2048],sounddir[2048],fixture[2048],linkdir[2048];
        snprintf(modeldir,sizeof modeldir,"%s/Data/Models",root);mkdirs(modeldir);
        snprintf(fixture,sizeof fixture,"%s/Original.XML",modeldir);touch(fixture);
        resolved("Data\\Models\\Original.XML",1,NULL);resolved("Data\\Models\\Renamed.XML",0,NULL);
        CHECK(move_file("C:\\Games\\Cryostasis\\Data\\Models\\Original.XML","C:\\Games\\Cryostasis\\Data\\Models\\Renamed.XML"));
        resolved("Data\\Models\\Original.XML",0,NULL);resolved("Data\\Models\\Renamed.XML",1,NULL);
        CHECK(delete_file("C:\\Games\\Cryostasis\\Data\\Models\\Renamed.XML"));CHECK(!rmdir(modeldir));
        snprintf(sounddir,sizeof sounddir,"%s/Data/Sounds",root);mkdirs(sounddir);listing_forget_parent(sounddir,0);
        snprintf(fixture,sizeof fixture,"%s/Deleted.XML",sounddir);touch(fixture);
        resolved("Data\\Sounds\\Deleted.XML",1,NULL);
        CHECK(delete_file("C:\\Games\\Cryostasis\\Data\\Sounds\\Deleted.XML"));
        resolved("Data\\Sounds\\Deleted.XML",0,NULL);CHECK(!rmdir(sounddir));
        snprintf(linkdir,sizeof linkdir,"%s/Data/Video",root);mkdirs(linkdir);listing_forget_parent(linkdir,0);
        snprintf(fixture,sizeof fixture,"%s/Link.DDS",linkdir);CHECK(!symlink(save,fixture));
        uint32_t linkerror=0;
        CHECK(create_file("C:\\Games\\Cryostasis\\Data\\Video\\Link.DDS",GENERIC_READ_,OPEN_EXISTING_,0,&linkerror)==WIN_INVALID_HANDLE);
        CHECK(linkerror==ERROR_ACCESS_DENIED_);CHECK(!unlink(fixture));CHECK(!rmdir(linkdir));
        resolved("data\\textures\\asset.dds",1,"/Data/Textures/Asset.DDS");
        /* A fresh directory exercises concurrent cached hits/misses/invalidation. */
        listing_forget(dir);
        pthread_t threads[4];
        for(int i=0;i<4;i++)CHECK(!pthread_create(&threads[i],NULL,resolve_thread,NULL));
        for(int i=0;i<1000;i++)listing_forget(dir);
        for(int i=0;i<4;i++)CHECK(!pthread_join(threads[i],NULL));
        /* Cached attributes agree with full resolution. */
        struct stat initial;
        CHECK(!stat_guest_path("C:\\Games\\Cryostasis\\Data\\Textures\\Asset.DDS", &initial));
        CHECK(initial.st_size==5);
        CHECK(stat_guest_path("C:\\Games\\Cryostasis\\Data\\Textures\\Missing.XML", &initial)==ERROR_FILE_NOT_FOUND_);
        find_t found={0};find_gather(&found,dir,"*.dds",0);CHECK(found.count==1&&found.found[0].st.st_size==5);
        void_object enumeration={.data=&found};find_destroy(&enumeration);
        CHECK(cacheable(dir));
        resolved("data\\textures\\new.cfg",0,NULL);
        uint32_t error=0;
        uint32_t h=create_file("C:\\Games\\Cryostasis\\data\\textures\\New.CFG",GENERIC_WRITE_,CREATE_NEW_,0,&error);
        CHECK(h!=WIN_INVALID_HANDLE&&!error);close_test(h);
        CHECK(!cacheable(dir));
        resolved("data\\textures\\new.cfg",1,"/Data/Textures/New.CFG");
        /* Same invalidators used by MoveFile/DeleteFile, after real mutations. */
        snprintf(other,sizeof other,"%s/New.CFG",dir);
        char renamed[2048];snprintf(renamed,sizeof renamed,"%s/Renamed.CFG",dir);
        CHECK(move_file("C:\\Games\\Cryostasis\\Data\\Textures\\New.CFG", "C:\\Games\\Cryostasis\\Data\\Textures\\Renamed.CFG"));
        resolved("data\\textures\\new.cfg",0,NULL);resolved("data\\textures\\renamed.cfg",1,NULL);
        CHECK(delete_file("C:\\Games\\Cryostasis\\Data\\Textures\\Renamed.CFG"));resolved("data\\textures\\renamed.cfg",0,NULL);
        /* Save changes made outside host API must also be immediately visible. */
        CHECK(!cacheable(save));
        resolved("Data\\Save\\new.sav",0,NULL);
        snprintf(other,sizeof other,"%s/NEW.SAV",save);touch(other);
        resolved("data\\save\\new.sav",1,"/Data/Save/NEW.SAV");CHECK(!unlink(other));
        resolved("Data\\Save\\new.sav",0,NULL);
        CHECK(!cacheable(data_root));
        /* Root configuration names and metadata never retain negative results. */
        resolved("config.cfg",0,NULL);
        find_t config_before={0};find_gather(&config_before,root,"*.cfg",0);CHECK(config_before.count==0);
        snprintf(other,sizeof other,"%s/config.cfg",root);touch(other);
        resolved("CONFIG.CFG",1,"/config.cfg");
        find_t config_after={0};find_gather(&config_after,root,"*.cfg",0);CHECK(config_after.count==1);
        void_object configs={.data=&config_after};find_destroy(&configs);
        struct stat st;CHECK(!cached_stat(other,&st)&&st.st_size==5);
        int cfg=open(other,O_WRONLY|O_APPEND);CHECK(cfg>=0);CHECK(write(cfg,"x",1)==1);close(cfg);
        CHECK(!cached_stat(other,&st)&&st.st_size==6);CHECK(!unlink(other));
        /* Symlinks must fall back to fstat, including a link to a directory. */
        snprintf(other,sizeof other,"%s/Link.DDS",dir);CHECK(!symlink(save,other));
        uint32_t linked=create_file("C:\\Games\\Cryostasis\\Data\\Textures\\Link.DDS",GENERIC_READ_,OPEN_EXISTING_,0,&error);
        CHECK(linked==WIN_INVALID_HANDLE&&error==ERROR_ACCESS_DENIED_);CHECK(!unlink(other));
        puts("PASS case-insensitive hits/misses, create-after-negative, rename/delete, live Save/userdata, 4-thread resolution");
    }
    fix_layer_test(root);
    /* Only test-created temporary files/directories. */
    for(unsigned i=0;i<LISTING_BUCKETS;i++)while(listings[i]) {dir_listing *l=listings[i];listings[i]=l->next;listing_free(l);}
#ifndef CRYO_BASELINE
    while(written_dirs) {written_dir *w=written_dirs;written_dirs=w->next;free(w->path);free(w);}
#endif
    CHECK(!unlink(asset));CHECK(!rmdir(dir));CHECK(!rmdir(save));
    snprintf(dir,sizeof dir,"%s/Data",root);CHECK(!rmdir(dir));CHECK(!rmdir(root));
    CHECK(!munmap(guest,2000000));
    return 0;
}
