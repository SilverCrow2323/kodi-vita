/*
 *  Copyright (C) 2026 SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Each Kodi add-on has a Python interpreter of its own, and each reads the same modules from the memory card
// again: 10 s for "requests" and what it needs, a dozen times at start-up. This keeps, for all of them, what one has
// read: compiled modules and the names in folders (python/sitecustomize.py). Python checks them against the source
// file or the folder as it always does; and whatever changes below an "addons" folder is forgotten here at once.

#define PY_SSIZE_T_CLEAN
#include <Python.h>

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define BUCKETS 1024
#define MOST (10u << 20)

typedef struct Entry
{
  struct Entry* next;
  size_t size;
  char* data;
  char key[];
} Entry;

static Entry* table[BUCKETS];
static size_t used;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;

static unsigned Bucket(const char* key)
{
  unsigned h = 5381;
  while (*key)
    h = h * 33 + (unsigned char)*key++;
  return h % BUCKETS;
}

static void Drop(Entry** at)
{
  Entry* e = *at;
  *at = e->next;
  used -= e->size + sizeof(Entry);
  free(e->data);
  free(e);
}

// all of them, or those whose key ends like this
static void Forget(const char* tail)
{
  const size_t n = tail ? strlen(tail) : 0;
  pthread_mutex_lock(&mutex);
  for (int i = 0; used && i < BUCKETS; i++)
    for (Entry** at = &table[i]; *at;)
    {
      const size_t k = strlen((*at)->key);
      if (!tail || (k >= n && !strcmp((*at)->key + k - n, tail)))
        Drop(at);
      else
        at = &(*at)->next;
    }
  pthread_mutex_unlock(&mutex);
}

void vita_shared_forget(void)
{
  Forget(NULL);
}

// a file or folder was made, written, renamed or removed
void vita_shared_changed(const char* path)
{
  const char* tail = path ? strstr(path, "/addons/") : NULL;
  if (tail && used)
    Forget(strstr(tail, "/__pycache__/") ? tail : NULL);
}

static PyObject* Get(PyObject* self, PyObject* args)
{
  const char* key;
  if (!PyArg_ParseTuple(args, "s", &key))
    return NULL;
  PyObject* result = NULL;
  pthread_mutex_lock(&mutex);
  for (Entry* e = table[Bucket(key)]; e; e = e->next)
    if (!strcmp(e->key, key))
    {
      result = PyBytes_FromStringAndSize(e->data, e->size);
      break;
    }
  pthread_mutex_unlock(&mutex);
  if (result || PyErr_Occurred())
    return result;
  Py_RETURN_NONE;
}

static PyObject* Put(PyObject* self, PyObject* args)
{
  const char *key, *data;
  Py_ssize_t size;
  if (!PyArg_ParseTuple(args, "sy#", &key, &data, &size))
    return NULL;
  Entry* e = malloc(sizeof(Entry) + strlen(key) + 1);
  char* copy = malloc(size ? size : 1);
  if (!e || !copy)
  {
    free(e);
    free(copy);
    Py_RETURN_NONE;
  }
  strcpy(e->key, key);
  memcpy(copy, data, size);
  e->data = copy;
  e->size = size;
  pthread_mutex_lock(&mutex);
  Entry** at = &table[Bucket(key)];
  while (*at)
    if (!strcmp((*at)->key, key))
      Drop(at);
    else
      at = &(*at)->next;
  if (used + size + sizeof(Entry) <= MOST)
  {
    e->next = NULL;
    *at = e;
    used += size + sizeof(Entry);
    e = NULL;
  }
  pthread_mutex_unlock(&mutex);
  if (e)
  {
    free(copy);
    free(e);
  }
  Py_RETURN_NONE;
}

static PyObject* Used(PyObject* self, PyObject* args)
{
  return PyLong_FromSize_t(used);
}

static PyMethodDef methods[] = {{"get", Get, METH_VARARGS, NULL},
                                {"put", Put, METH_VARARGS, NULL},
                                {"used", Used, METH_NOARGS, NULL},
                                {NULL, NULL, 0, NULL}};
static PyModuleDef_Slot slots[] = {{0, NULL}};
static struct PyModuleDef module = {
    PyModuleDef_HEAD_INIT, .m_name = "_vitashare", .m_size = 0, .m_methods = methods, .m_slots = slots};

PyObject* PyInit__vitashare(void)
{
  return PyModuleDef_Init(&module);
}
