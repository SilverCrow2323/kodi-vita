/*
 * PyCryptodome's C code, for a Python without ctypes or cffi.
 *
 * PyCryptodome loads its C code as shared libraries. There are none on the
 * Vita: the code is in the executable, and this module gives its functions
 * by name. _raw_api.py is the Python half.
 *
 *   lookup("Cryptodome.Cipher._raw_cbc", "CBC_encrypt") -> address
 *   call(address, args) -> the function's int
 *
 * An argument is None (a null pointer), an int, a buffer (a pointer to what
 * is in it, held for the call), or a tuple of one int (64 bits).
 */
#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <stdint.h>
#include <string.h>

#include "table.h" /* made by pycrypto.sh: functions[], by name */

#define MAX_ARGS 12
#define MAX_WORDS 16

typedef uintptr_t W;
typedef int (*Function)(W, W, W, W, W, W, W, W, W, W, W, W, W, W, W, W);

static PyObject *lookup(PyObject *self, PyObject *args)
{
	const char *module, *name;
	size_t lo = 0, hi = sizeof(functions) / sizeof(functions[0]);
	char key[128];

	(void)self;
	if (!PyArg_ParseTuple(args, "ss", &module, &name))
		return NULL;
	if (name[0] == '\0') { /* is there such a module? */
		size_t n = strlen(module);

		for (lo = 0; lo < hi; lo++)
			if (strncmp(functions[lo].name, module, n) == 0 &&
			    functions[lo].name[n] == '.')
				Py_RETURN_TRUE;
	}
	if (snprintf(key, sizeof(key), "%s.%s", module, name) < (int)sizeof(key)) {
		while (lo < hi) {
			size_t mid = (lo + hi) / 2;
			int c = strcmp(key, functions[mid].name);

			if (c == 0)
				return PyLong_FromVoidPtr(functions[mid].address);
			if (c < 0)
				hi = mid;
			else
				lo = mid + 1;
		}
	}
	return PyErr_Format(PyExc_AttributeError, "no function %s in %s", name, module);
}

/* its place in the table, or -1 */
static int find(void *address)
{
	size_t i;

	for (i = 0; i < sizeof(functions) / sizeof(functions[0]); i++)
		if (functions[i].address == address)
			return (int)i;
	return -1;
}

/* These take from milliseconds to seconds. Other threads must have Python's
 * lock meanwhile: an add-on that makes an RSA key stopped all the others.
 * (ctypes always lets go of it, which costs more than most calls here.) */
static int slow(int function)
{
	static const char *const names[] = {
		"monty_pow", "monty_multiply", "_scalar", "scryptROMix",
		"EKSBlowfish", "bcrypt", NULL
	};
	int i;

	for (i = 0; names[i] != NULL; i++)
		if (strstr(functions[function].name, names[i]) != NULL)
			return 1;
	return 0;
}

static PyObject *call(PyObject *self, PyObject *const *args, Py_ssize_t nargs)
{
	Py_buffer held[MAX_ARGS];
	PyObject *result = NULL;
	W w[MAX_WORDS] = { 0 };
	int n = 0, nheld = 0, function, value;
	size_t bytes = 0;
	Py_ssize_t i;
	void *address;

	(void)self;
	if (nargs < 1 || nargs - 1 > MAX_ARGS) {
		PyErr_SetString(PyExc_TypeError, "call: a function and up to 12 arguments");
		return NULL;
	}
	address = PyLong_AsVoidPtr(args[0]);
	if (address == NULL && PyErr_Occurred())
		return NULL;
	function = find(address);
	if (function < 0) {
		PyErr_SetString(PyExc_ValueError, "call: not one of its functions");
		return NULL;
	}
	for (i = 1; i < nargs; i++) {
		PyObject *a = args[i];

		if (a == Py_None) {
			w[n++] = 0;
		} else if (PyLong_Check(a)) {
			size_t v = PyLong_AsSize_t(a);

			if (v == (size_t)-1 && PyErr_Occurred())
				goto done;
			w[n++] = v;
		} else if (PyTuple_Check(a) && PyTuple_GET_SIZE(a) == 1) {
			uint64_t v = PyLong_AsUnsignedLongLong(PyTuple_GET_ITEM(a, 0));

			if (v == (uint64_t)-1 && PyErr_Occurred())
				goto done;
			if (sizeof(W) == 8) {
				w[n++] = (W)v;
			} else {
				/* AAPCS: from an even register, or 8 byte aligned */
				n += n & 1;
				w[n++] = (W)v;
				w[n++] = (W)(v >> 32);
			}
		} else {
			if (PyObject_GetBuffer(a, &held[nheld], PyBUF_SIMPLE) < 0)
				goto done;
			bytes += (size_t)held[nheld].len;
			w[n++] = (W)held[nheld++].buf;
		}
		if (n > MAX_WORDS - 3) {
			PyErr_SetString(PyExc_TypeError, "call: too many arguments");
			goto done;
		}
	}
	/* words it does not take are the caller's to clean up: no harm */
#define CALL value = ((Function)address)(w[0], w[1], w[2], w[3], w[4], w[5], w[6], \
		w[7], w[8], w[9], w[10], w[11], w[12], w[13], w[14], w[15])
	if (bytes > 16384 || slow(function)) {
		Py_BEGIN_ALLOW_THREADS
		CALL;
		Py_END_ALLOW_THREADS
	} else {
		CALL;
	}
	result = PyLong_FromLong(value);
done:
	while (nheld > 0)
		PyBuffer_Release(&held[--nheld]);
	return result;
}

static PyMethodDef methods[] = {
	{ "lookup", lookup, METH_VARARGS, "A function's address." },
	{ "call", (PyCFunction)(void (*)(void))call, METH_FASTCALL, "Call a function." },
	{ NULL, NULL, 0, NULL }
};

static struct PyModuleDef module = {
	PyModuleDef_HEAD_INIT, "_vitacffi", NULL, 0, methods, NULL, NULL, NULL, NULL
};

PyMODINIT_FUNC PyInit__vitacffi(void)
{
	return PyModule_Create(&module);
}
