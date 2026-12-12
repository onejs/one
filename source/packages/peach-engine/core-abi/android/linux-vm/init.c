// pid 1 of the Linux VM a macOS host runs the Android Bun in. the launcher shares a
// request directory as "one": the host directories to mount at their own paths
// (mounts), symbolic links to create (links), the command (argv, env, cwd) and the host
// clock (time). init relays the command's stdout and stderr, pipes as on a build host,
// to hvc0 and hvc1, writes its exit status to the request directory and powers off.
// for an x86_64 command the launcher also shares Rosetta as "rosetta" and leaves a
// rosetta file in the request, and the kernel runs x86_64 programs through it.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

static void fail(const char *what) {
  dprintf(2, "one-linux-vm: %s: %s\n", what, strerror(errno));
  reboot(RB_POWER_OFF);
  _exit(1);
}

static char *read_file(const char *name, size_t *size) {
  char path[64];
  snprintf(path, sizeof path, "/run/one/%s", name);
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) fail(path);
  struct stat info;
  if (fstat(fd, &info)) fail(path);
  char *data = malloc(info.st_size + 1);
  size_t done = 0;
  while (done < (size_t)info.st_size) {
    ssize_t count = read(fd, data + done, info.st_size - done);
    if (count <= 0) fail(path);
    done += count;
  }
  close(fd);
  data[done] = 0;
  *size = done;
  return data;
}

// a file of NUL-terminated strings as a NULL-terminated array
static char **read_list(const char *name) {
  size_t size;
  char *data = read_file(name, &size);
  size_t count = 0;
  for (size_t at = 0; at < size; at++) count += !data[at];
  char **list = calloc(count + 1, sizeof *list);
  for (size_t at = 0, index = 0; index < count; at += strlen(data + at) + 1)
    list[index++] = data + at;
  return list;
}

static void make_directories(char *path) {
  for (char *slash = strchr(path + 1, '/');; slash = strchr(slash + 1, '/')) {
    if (slash) *slash = 0;
    if (mkdir(path, 0755) && errno != EEXIST) fail(path);
    if (!slash) return;
    *slash = '/';
  }
}

static void write_file(const char *path, const char *text) {
  int fd = open(path, O_WRONLY | O_CLOEXEC);
  if (fd < 0 || write(fd, text, strlen(text)) != (ssize_t)strlen(text)) fail(path);
  close(fd);
}

static int open_port(const char *path) {
  int fd = open(path, O_WRONLY | O_NOCTTY);
  if (fd < 0) fail(path);
  struct termios mode;
  if (tcgetattr(fd, &mode)) fail(path);
  cfmakeraw(&mode);
  if (tcsetattr(fd, TCSANOW, &mode)) fail(path);
  return fd;
}

int main(void) {
  if (mount("devtmpfs", "/dev", "devtmpfs", 0, 0)) fail("/dev");
  int out = open_port("/dev/hvc0"), err = open_port("/dev/hvc1");
  dup2(err, 2);
  if (mount("proc", "/proc", "proc", 0, 0)) fail("/proc");
  if (mount("sysfs", "/sys", "sysfs", 0, 0)) fail("/sys");
  if (mount("one", "/run/one", "virtiofs", 0, 0)) fail("/run/one");

  if (!access("/run/one/rosetta", F_OK)) {
    if (mkdir("/run/rosetta", 0755)) fail("/run/rosetta");
    if (mount("rosetta", "/run/rosetta", "virtiofs", MS_RDONLY, 0)) fail("/run/rosetta");
    if (mount("binfmt_misc", "/proc/sys/fs/binfmt_misc", "binfmt_misc", 0, 0))
      fail("binfmt_misc");
    // Apple's x86_64 ELF executable and shared object match
    write_file("/proc/sys/fs/binfmt_misc/register",
               ":rosetta:M::"
               "\\x7fELF\\x02\\x01\\x01\\x00\\x00\\x00\\x00\\x00\\x00\\x00\\x00\\x00\\x02\\x00\\x3e\\x00:"
               "\\xff\\xff\\xff\\xff\\xff\\xfe\\xfe\\x00\\xff\\xff\\xff\\xff\\xff\\xff\\xff\\xff\\xfe\\xff\\xff\\xff:"
               "/run/rosetta/rosetta:F");
  }

  size_t size;
  struct timespec now = {.tv_sec = strtoll(read_file("time", &size), 0, 10)};
  clock_settime(CLOCK_REALTIME, &now);
  char **mounts = read_list("mounts");
  for (size_t index = 0; mounts[index]; index += 2) {
    make_directories(mounts[index + 1]);
    if (mount(mounts[index], mounts[index + 1], "virtiofs", 0, 0)) fail(mounts[index + 1]);
  }
  char **links = read_list("links");
  for (size_t index = 0; links[index]; index += 2)
    if (symlink(links[index + 1], links[index])) fail(links[index]);
  char **argv = read_list("argv"), **env = read_list("env");
  char *cwd = read_file("cwd", &size);

  int pipes[2][2];
  if (pipe2(pipes[0], O_CLOEXEC) || pipe2(pipes[1], O_CLOEXEC)) fail("pipe");
  pid_t child = fork();
  if (child < 0) fail("fork");
  if (!child) {
    int input = open("/dev/null", O_RDONLY);
    dup2(input, 0);
    dup2(pipes[0][1], 1);
    dup2(pipes[1][1], 2);
    if (chdir(cwd)) fail(cwd);
    execve(argv[0], argv, env);
    fail(argv[0]);
  }
  close(pipes[0][1]);
  close(pipes[1][1]);
  struct pollfd streams[2] = {{pipes[0][0], POLLIN}, {pipes[1][0], POLLIN}};
  int ports[2] = {out, err};
  for (int open_streams = 2; open_streams;) {
    if (poll(streams, 2, -1) < 0) {
      if (errno == EINTR) continue;
      fail("poll");
    }
    for (int index = 0; index < 2; index++) {
      if (!streams[index].revents) continue;
      char buffer[65536];
      ssize_t count = read(streams[index].fd, buffer, sizeof buffer);
      if (count <= 0) {
        streams[index].fd = -1;
        open_streams--;
        continue;
      }
      for (ssize_t done = 0, wrote; done < count; done += wrote)
        if ((wrote = write(ports[index], buffer + done, count - done)) < 0) fail("hvc");
    }
  }
  int status = 0;
  for (pid_t done; (done = wait(&status)) != child;)
    if (done < 0 && errno != EINTR) fail("wait");
  int code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
  int fd = open("/run/one/status", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) fail("/run/one/status");
  dprintf(fd, "%d\n", code);
  fsync(fd);
  close(fd);
  tcdrain(out);
  tcdrain(err);
  sync();
  reboot(RB_POWER_OFF);
  return 0;
}
