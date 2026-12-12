#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "user/user.h"

#define CHUNK 8192

static char buf[CHUNK];
static char buf2[CHUNK];

static uint64 state;

static void
rng_seed(uint64 s)
{
  state = s;
}

static uchar
rng_next(void)
{
  state = state * 6364136223846793005ULL + 1442695040888963407ULL;
  return (uchar)(state >> 56);
}

static uint64
parse_u64(char *s)
{
  uint64 v = 0;
  if(*s == 0)
    return 0;
  while(*s >= '0' && *s <= '9'){
    v = v * 10 + (*s - '0');
    s++;
  }
  return v;
}

static int
do_create(char *name, uint64 size, uint64 seed)
{
  int fd = open(name, O_CREATE | O_WRONLY | O_TRUNC);
  if(fd < 0){
    printf("ERROR: cannot create %s\n", name);
    return 1;
  }
  rng_seed(seed);
  uint64 done = 0;
  while(done < size){
    int n = (size - done > CHUNK) ? CHUNK : (int)(size - done);
    for(int i = 0; i < n; i++)
      buf[i] = rng_next();
    int w = write(fd, buf, n);
    if(w != n){
      printf("WRITE ERROR: wrote %d of %d bytes at offset %ld\n",
             w < 0 ? 0 : w, n, done);
      close(fd);
      return 1;
    }
    done += n;
  }
  close(fd);
  printf("OK: created %s, %ld bytes\n", name, size);
  return 0;
}

static int
do_check(char *name, uint64 size, uint64 seed)
{
  int fd = open(name, O_RDONLY);
  if(fd < 0){
    printf("ERROR: cannot open %s\n", name);
    return 1;
  }

  struct stat st;
  if(fstat(fd, &st) < 0){
    printf("ERROR: fstat failed\n");
    close(fd);
    return 1;
  }
  if(st.size != size){
    printf("SIZE MISMATCH: file size %ld, expected %ld\n", st.size, size);
    close(fd);
    return 1;
  }

  rng_seed(seed);
  uint64 done = 0;
  while(done < size){
    int n = (size - done > CHUNK) ? CHUNK : (int)(size - done);
    int r = read(fd, buf, n);
    if(r < 0){
      printf("READ ERROR at offset %ld\n", done);
      close(fd);
      return 1;
    }
    if(r == 0){
      printf("SIZE MISMATCH: unexpected EOF at offset %ld, expected %ld\n",
             done, size);
      close(fd);
      return 1;
    }
    for(int i = 0; i < r; i++){
      uchar e = rng_next();
      if((uchar)buf[i] != e){
        printf("CONTENT MISMATCH at offset %ld: got 0x%x, expected 0x%x\n",
               done + i, (uchar)buf[i], e);
        close(fd);
        return 1;
      }
    }
    done += r;
  }
  if(read(fd, buf, 1) > 0){
    printf("SIZE MISMATCH: file longer than %ld bytes\n", size);
    close(fd);
    return 1;
  }
  close(fd);
  printf("OK: %s matches (%ld bytes)\n", name, size);
  return 0;
}

static int
do_corrupt(char *name, uint64 off)
{
  uchar old;
  int fd = open(name, O_RDONLY);
  if(fd < 0){
    printf("ERROR: cannot open %s\n", name);
    return 1;
  }
  uint64 pos = 0;
  while(pos <= off){
    uint64 want = off + 1 - pos;
    int n = want > CHUNK ? CHUNK : (int)want;
    int r = read(fd, buf2, n);
    if(r <= 0){
      printf("ERROR: offset %ld is beyond end of file\n", off);
      close(fd);
      return 1;
    }
    pos += r;
    if(pos > off)
      old = (uchar)buf2[r - 1];
  }
  close(fd);

  fd = open(name, O_RDWR);
  if(fd < 0){
    printf("ERROR: cannot reopen %s\n", name);
    return 1;
  }
  pos = 0;
  while(pos < off){
    uint64 want = off - pos;
    int n = want > CHUNK ? CHUNK : (int)want;
    int r = read(fd, buf2, n);
    if(r <= 0){
      printf("ERROR: read failed while seeking\n");
      close(fd);
      return 1;
    }
    pos += r;
  }
  uchar nv = old ^ 0x01;
  if(write(fd, &nv, 1) != 1){
    printf("WRITE ERROR while corrupting\n");
    close(fd);
    return 1;
  }
  close(fd);
  printf("OK: corrupted byte at offset %ld: 0x%x -> 0x%x\n", off, old, nv);
  return 0;
}

static void
usage(void)
{
  printf("usage:\n"
         "  bigtest create  <file> <size> <seed>\n"
         "  bigtest check   <file> <size> <seed>\n"
         "  bigtest corrupt <file> <offset>\n");
  exit(1);
}

int
main(int argc, char *argv[])
{
  if(argc < 3)
    usage();
  if(strcmp(argv[1], "create") == 0 && argc == 5)
    exit(do_create(argv[2], parse_u64(argv[3]), parse_u64(argv[4])));
  if(strcmp(argv[1], "check") == 0 && argc == 5)
    exit(do_check(argv[2], parse_u64(argv[3]), parse_u64(argv[4])));
  if(strcmp(argv[1], "corrupt") == 0 && argc == 4)
    exit(do_corrupt(argv[2], parse_u64(argv[3])));
  usage();
  return 0;
}