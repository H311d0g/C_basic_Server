#include <asm-generic/errno-base.h>
#include <asm-generic/socket.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <stddef.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <stdio.h>
#include <netdb.h>
#include <string.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/sendfile.h>
#include <sys/wait.h>
#include <signal.h>
#include <errno.h>
#define PORT "6969"
#define BACKLOG 10
#define DATA 4096

void sigchld_handler(int s)
{
  (void)s;
  int saved_errno = errno;

  while(waitpid(-1,NULL,WNOHANG) > 0);

  errno = saved_errno;
}
void *get_in_addr(struct sockaddr *sa)
{
  if(sa->sa_family == AF_INET){
    return &(((struct sockaddr_in*)sa)->sin_addr);
  }

  return &(((struct sockaddr_in6*)sa)->sin6_addr);
}

int main(void)
{
  int sockfd, new_fd;
  struct addrinfo hints, *servinfo, *p;
  struct sigaction sa;
  struct sockaddr_storage their_addr; //Connectors address infor

  socklen_t sin_size;
  int yes = 1;
  char s[INET6_ADDRSTRLEN];
  int rv;

  memset(&hints, 0, sizeof hints);
  hints.ai_family     = AF_INET;
  hints.ai_socktype   = SOCK_STREAM;
  hints.ai_flags      = AI_PASSIVE;

  if((rv = getaddrinfo(NULL, PORT, &hints, &servinfo)) != 0){
    fprintf(stderr, "getaddrinfo: %s\n",gai_strerror(rv));
    return 1;
  }

  for(p = servinfo; p!= NULL; p = p -> ai_next){
    if((sockfd = socket(p->ai_family, p->ai_socktype, p->ai_protocol)) == -1){
      perror("server: socket");
      continue;
    }

    if(setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(int)) == -1){
      perror("setsockopt");
      exit(1);
    }

    if(bind(sockfd, p->ai_addr, p->ai_addrlen) == -1){
      close(sockfd);
      perror("server: bind");
      continue;
    }
    break;
  }

  freeaddrinfo(servinfo);

  if(listen(sockfd, BACKLOG) == -1){
    perror("listen");
    exit(1);
  }

  sa.sa_handler = sigchld_handler;
  sigemptyset(&sa.sa_mask);
  sa.sa_flags  = SA_RESTART;
  if(sigaction(SIGCHLD, &sa, NULL) == -1){
    perror("sigaction");
    exit(1);
  }

  printf("server: waiting for connections...");
  while(1){
    sin_size = sizeof their_addr;
    new_fd = accept(sockfd, (struct sockaddr *)&their_addr, &sin_size);
    if(new_fd == -1){
      perror("accept");
      continue;
    }
    inet_ntop(their_addr.ss_family, get_in_addr((struct sockaddr *)&their_addr), s, sizeof s);
    printf("server: got connection from %s\n",s);
    // This is where magic starts 
    if(!fork()){//identifies the child process
      close(sockfd);
      int filefd = open("index.html", O_RDONLY);
      if(filefd < 0){
        perror("open");
        close(new_fd);
        exit(1);
      }
      struct stat st;
      if(fstat(filefd, &st) == -1){
        perror("fstat");
        close(filefd);
        close(new_fd);
        exit(1);
      }
      off_t file_sz = st.st_size;
      char header[512];
      int header_len = snprintf(header, sizeof(header),
                                "HTTP/1.1 200 OK\r\n"
                                        "Content-Type: text/html\r\n"
                                        "Content-Length: %ld\r\n"
                                        "\r\n",
                                        (long)file_sz);

      if(send(new_fd, header,header_len,0) == -1){
        perror("send headers");
        close(filefd);
        close(new_fd);
        exit(1);
      }
      off_t offset = 0;
      off_t remaining = file_sz;
      while(remaining > 0){
        ssize_t n = sendfile(new_fd, filefd, &offset, (size_t)remaining);
        if(n == -1){
          if(errno == EINTR)
            continue;
          perror("sendfile");
          break;
        }
        if(n == 0)
          break;
        offset += n;
        remaining -= n;
      }
      close(filefd);
      close(new_fd);
      exit(0);
    }
    close(new_fd);
  }

  return 0;

}

