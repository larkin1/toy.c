#include <errno.h>
#include <netdb.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#define HOST "127.0.0.1"
#define PORT "9000"

/// if ssl == NULL, use tcp
typedef struct {
  int fd;
  SSL *ssl;
} conn;

int conn_read(conn *c, void *buf, int len) {
  if (c->ssl == NULL) {
    ssize_t n = read(c->fd, buf, len);
    if (n == -1)
      perror("read");
    return n;
  }

  int n = SSL_read(c->ssl, buf, len);
  if (n > 0)
    return n;
  if (SSL_get_error(c->ssl, n) == SSL_ERROR_ZERO_RETURN)
    return 0;
  ERR_print_errors_fp(stderr);
  return -1;
};

int conn_read_all(conn *c, void *buf, int len) {
  int used = 0;
  char *p = buf;

  while (used < len) {
    int n = conn_read(c, p + used, len - used);
    if (n == -1) {
      return -1;
    }
    if (n == 0) {
      return -1;
    }
    used += n;
  }
  return used;
}

int conn_write_all(conn *c, const void *buf, ssize_t len) {
  ssize_t written = 0;
  const char *p = buf;

  if (c->ssl == NULL) {
    while (len > written) {
      ssize_t n = write(c->fd, p + written, len - written);
      if (n == -1) {
        perror("write");
        return -1;
      }
      written += n;
    }
  } else {
    while (len > written) {
      ssize_t n = SSL_write(c->ssl, p + written, len - written);
      if (n <= 0) {
        ERR_print_errors_fp(stderr);
        return -1;
      }
      written += n;
    }
  }

  return 0;
};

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

SSL_CTX *make_ctx() {
  SSL_CTX *ctx = SSL_CTX_new(TLS_client_method());
  if (ctx != NULL) {
    SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, NULL);
    if (SSL_CTX_set_default_verify_paths(ctx) == 0) {
      SSL_CTX_free(ctx);
      return NULL;
    }
    return ctx;
  }
  return NULL;
}

int conn_open(conn *c, SSL_CTX *ctx, const char *host, const char *port) {
  int sfd = tcp_connect(host, port);

  if (sfd == -1) {
    fprintf(stderr, "TCP connection failed.");
    return -1;
  }

  if (ctx != NULL) {
    SSL *ssl = SSL_new(ctx);
    if (ssl == NULL) {
      SSL_free(ssl);
      close(sfd);
      return -1;
    }
    SSL_set_fd(ssl, sfd);
    SSL_set_tlsext_host_name(ssl, host);
    if (SSL_set1_host(ssl, host) != 1) {
      SSL_free(ssl);
      close(sfd);
      return -1;
    }

    int ssl_result = SSL_connect(ssl);
    if (ssl_result != 1) {

      int e = SSL_get_error(ssl, ssl_result);
      fprintf(stderr, "SSL_connect: ssl error %d, verify: %s, errno: %s\n", e,
              X509_verify_cert_error_string(SSL_get_verify_result(ssl)),
              strerror(errno));

      ERR_print_errors_fp(stderr);
      SSL_free(ssl);
      close(sfd);
      return -1;
    }

    c->fd = sfd;
    c->ssl = ssl;

    return 0;
  }

  c->fd = sfd;
  c->ssl = NULL;

  return 0;
}

int conn_close(conn *c) {
  if (c->ssl != NULL) {
    SSL_shutdown(c->ssl);
    SSL_free(c->ssl);
    c->ssl = NULL;
  }
  close(c->fd);
  c->fd = -1;
  return 0;
}

int read_headers(conn *c, char *buf, int cap, int *body) {
  int used = 0;

  while (1) {
    if (used >= cap) {
      fprintf(stderr, "Headers too long\n");
      return -1;
    }
    int use = conn_read(c, buf + used, cap - used);
    if (use == 0) {
      fprintf(stderr, "Connection closed by the server\n");
      return -1;
    }
    if (use == -1) {
      fprintf(stderr, "Error while recieving data\n");
      return -1;
    }

    used += use;

    char *end = memmem(buf, used, "\r\n\r\n", 4);
    if (end != NULL) {
      *body = ((end - buf) + 4);
      return used;
    }
  }
}

int ws_send_text(conn *c, const char *msg, int len) {
  if (len > 125 || len < 0) {
    return -1;
  }

  unsigned char rand[4];
  if (getrandom(rand, 4, 0) != 4) {
    perror("getrandom");
    return -1;
  }

  unsigned char frame[125 + 6] = {
      0x81,
      0x80 | len,
  };

  for (int i = 0; i < 4; i++) {
    frame[i + 2] = rand[i];
  }

  for (int i = 6; i < len + 6; i++) {
    char x = msg[i - 6] ^ rand[(i - 6) % 4];
    frame[i] = x;
  }

  if (conn_write_all(c, frame, len + 6) == -1) {
    fprintf(stderr, "failed to write data to the socket\n");
    return -1;
  }

  return 0;
}

int ws_read_text(conn *c, char *buf, int cap) {
  unsigned char head[2];

  if (conn_read_all(c, head, 2) == -1) {
    return -1;
  }

  // keeps the last 7 bits, discards the first. (0x7f == 0b01111111).
  int len = head[1] & 0x7f;

  if (len > 125) {
    fprintf(stderr, "incoming data is too large");
    return -1;
  }

  if (len > cap) {
    fprintf(stderr, "incoming data is larger than cap");
    return -1;
  }

  if (conn_read_all(c, buf, len) == -1) {
    return -1;
  }

  return len;
}

int ws_read(conn *c, char *buf, int cap) { return 0; }

int main(void) {
  char *url = HOST;
  char *port = PORT;

  conn c;
  if (conn_open(&c, NULL, url, port) == -1) {
    exit(1);
  }

  char *request = "GET / HTTP/1.1\r\n"
                  "Host:" HOST ":" PORT "\r\n"
                  "Upgrade: websocket\r\n"
                  "Connection: Upgrade\r\n"
                  "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                  "Sec-WebSocket-Version: 13\r\n"
                  "\r\n";

  size_t size_to_write = strlen(request);
  if (conn_write_all(&c, request, size_to_write) == -1) {
    conn_close(&c);
    exit(1);
  }

  char buf[4096];
  int body;
  int n = read_headers(&c, buf, sizeof(buf), &body);
  if (n == -1) {
    conn_close(&c);
    exit(1);
  }

  const char *d = "test";

  if (ws_send_text(&c, d, strlen(d)) == -1) {
    conn_close(&c);
    exit(1);
  }

  fprintf(stderr, "leftover: %d bytes\n", n - body);

  fwrite(buf, 1, n, stdout);

  while (1) {
    char msg[126];
    int m = ws_read_text(&c, msg, sizeof(msg));
    if (m == -1) {
      conn_close(&c);
      exit(1);
    }
    fwrite(msg, 1, m, stdout);
    if (m >= 4 && memcmp(msg, "exit", 4) == 0)
      break;
  }

  printf("\n");

  conn_close(&c);
  exit(0);
}
