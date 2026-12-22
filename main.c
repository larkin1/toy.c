#include <netdb.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

int tcp_connect(const char *host, const char *port) {
  struct addrinfo hints;
  struct addrinfo *result, *rp;

  memset(&hints, 0, sizeof(hints));

  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_flags = AI_ADDRCONFIG;
  hints.ai_protocol = 0;

  int r = getaddrinfo(host, port, &hints, &result);
  if (r != 0) {
    fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(r));
    return -1;
  };

  int sfd;
  for (rp = result; rp != NULL; rp = rp->ai_next) {
    sfd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
    if (sfd == -1)
      continue;
    if (connect(sfd, rp->ai_addr, rp->ai_addrlen) != -1)
      break;
    close(sfd);
  };

  freeaddrinfo(result);

  if (rp == NULL) {
    fprintf(stderr, "Could not connect\n");
    return -1;
  }

  return sfd;
}

int main(void) {
  char *url = "example.com";
  char *port = "443";

  int sfd = tcp_connect(url, port);

  if (sfd == -1) {
    fprintf(stderr, "TCP connection failed.");
    exit(1);
  }

  SSL_CTX *ctx = SSL_CTX_new(TLS_client_method());
  SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, NULL);
  SSL_CTX_set_default_verify_paths(ctx);

  SSL *ssl = SSL_new(ctx);
  SSL_set_fd(ssl, sfd);
  SSL_set_tlsext_host_name(ssl, url);
  SSL_set1_host(ssl, url);

  int ssl_result = SSL_connect(ssl);
  if (ssl_result != 1) {
    ERR_print_errors_fp(stderr);
    exit(1);
  }

  char *request =
      "GET / HTTP/1.1\r\nHost:example.com\r\nConnection: close\r\n\r\n";

  size_t size_to_write = strlen(request);
  size_t written = 0;
  while (size_to_write > written) {
    int n = SSL_write(ssl, request + written, size_to_write - written);
    if (n <= 0) {
      ERR_print_errors_fp(stderr);
      exit(1);
    }
    written += n;
  }

  char buf[5000];
  int nread;
  while ((nread = SSL_read(ssl, buf, sizeof(buf))) > 0)
    fwrite(buf, 1, nread, stdout);
  if (SSL_get_error(ssl, nread) != SSL_ERROR_ZERO_RETURN) {
    ERR_print_errors_fp(stderr);
    exit(1);
  }

  printf("\n");

  SSL_shutdown(ssl);
  SSL_free(ssl);
  close(sfd);
  SSL_CTX_free(ctx);

  exit(0);
}
