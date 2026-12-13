#include <netdb.h>
#include <openssl/ssl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

int main(void) {
  char *url = "example.com";
  char *port = "80";

  struct addrinfo hints;
  struct addrinfo *result, *rp;

  memset(&hints, 0, sizeof(hints)); // fills hints with 0

  // defines params for addrinfo
  hints.ai_family = AF_UNSPEC;     // IPv4 or IPv6
  hints.ai_socktype = SOCK_STREAM; // TCP
  hints.ai_flags = AI_ADDRCONFIG;  // only accept families we can use
  hints.ai_protocol = 0;           // default for the socktype

  // getaddrinfo performs a dns lookup, and returns a list of possible
  // connections we could make
  int r = getaddrinfo(url, port, &hints, &result);
  if (r != 0) {
    fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(r));
    exit(1);
  };

  // here, we attempt to connect to all of the connections that getaddrinfo
  // returned, and use the first one that works.
  int sfd;
  for (rp = result; rp != NULL; rp = rp->ai_next) {
    sfd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
    if (sfd == -1)
      continue;
    if (connect(sfd, rp->ai_addr, rp->ai_addrlen) != -1)
      break;
    close(sfd);
  };

  freeaddrinfo(result); // free the result of getaddrinfo

  if (rp == NULL) {
    fprintf(stderr, "Could not connect\n");
    exit(1);
  }

  // this is the request (kinda weird format, from what i've seen elsewhere)
  char *request =
      "GET / HTTP/1.1\r\nHost:example.com\r\nConnection: close\r\n\r\n";

  // write to the socket
  size_t size_to_write = strlen(request);
  size_t written = 0;
  while (size_to_write > written) {
    ssize_t n = write(sfd, request + written, size_to_write - written);
    if (n == -1) {
      perror("write");
      exit(1);
    }
    written += n;
  }

  // read the result, until we're sent nothing, and the connection is closed by
  // the server
  char buf[5000];
  ssize_t nread;
  while ((nread = read(sfd, buf, sizeof(buf))) > 0)
    fwrite(buf, 1, nread, stdout);
  if (nread == -1) {
    perror("read");
    exit(1);
  }

  printf("\n");

  close(sfd); // the OS does this anyway, but it's not detremental, and will be
              // important if we need to do multiple connections in the same
              // process run

  exit(0);
}
