/* Tiene in memoria i certificati radice gia' letti: rileggerli dal file a ogni
 * connessione HTTPS costa secondi. I certificati e la verifica non cambiano;
 * se il file cambia (data o dimensione) viene riletto. */
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/x509.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#define SLOTS 6

int __real_X509_STORE_load_locations(X509_STORE* store, const char* file, const char* path);

static struct
{
  char name[512];
  long long mtime, size;
  STACK_OF(X509) * certs;
} cache[SLOTS];
static int nextSlot;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static STACK_OF(X509) * readAll(const char* file)
{
  STACK_OF(X509)* out = NULL;
  STACK_OF(X509_INFO)* info = NULL;
  BIO* bio = BIO_new_file(file, "r");
  if (!bio)
    return NULL;
  info = PEM_X509_INFO_read_bio(bio, NULL, NULL, NULL);
  BIO_free(bio);
  if (!info)
    return NULL;
  out = sk_X509_new_null();
  for (int i = 0; out && i < sk_X509_INFO_num(info); i++)
  {
    X509_INFO* it = sk_X509_INFO_value(info, i);
    /* Liste di revoca o chiavi nel file: lascia fare a OpenSSL. */
    if (it->crl || it->x_pkey || !it->x509 || !sk_X509_push(out, it->x509))
    {
      sk_X509_pop_free(out, X509_free);
      out = NULL;
      break;
    }
    it->x509 = NULL;
  }
  sk_X509_INFO_pop_free(info, X509_INFO_free);
  if (out && sk_X509_num(out) == 0)
  {
    sk_X509_free(out);
    out = NULL;
  }
  return out;
}

int __wrap_X509_STORE_load_locations(X509_STORE* store, const char* file, const char* path)
{
  struct stat st;
  int done = 0;

  if (!file || path || strlen(file) >= sizeof(cache[0].name) || stat(file, &st) != 0)
    return __real_X509_STORE_load_locations(store, file, path);

  pthread_mutex_lock(&lock);
  int s;
  for (s = 0; s < SLOTS; s++)
    if (cache[s].certs && !strcmp(cache[s].name, file))
      break;
  if (s < SLOTS && (cache[s].mtime != (long long)st.st_mtime || cache[s].size != (long long)st.st_size))
  {
    sk_X509_pop_free(cache[s].certs, X509_free);
    cache[s].certs = readAll(file);
    cache[s].mtime = st.st_mtime;
    cache[s].size = st.st_size;
  }
  else if (s == SLOTS)
  {
    STACK_OF(X509)* certs = readAll(file);
    if (certs)
    {
      s = nextSlot;
      nextSlot = (nextSlot + 1) % SLOTS;
      if (cache[s].certs)
        sk_X509_pop_free(cache[s].certs, X509_free);
      strcpy(cache[s].name, file);
      cache[s].mtime = st.st_mtime;
      cache[s].size = st.st_size;
      cache[s].certs = certs;
    }
  }
  if (s < SLOTS && cache[s].certs)
  {
    done = 1;
    for (int i = 0; done && i < sk_X509_num(cache[s].certs); i++)
      done = X509_STORE_add_cert(store, sk_X509_value(cache[s].certs, i));
  }
  pthread_mutex_unlock(&lock);
  if (done)
    return 1;
  ERR_clear_error();
  return __real_X509_STORE_load_locations(store, file, path);
}
