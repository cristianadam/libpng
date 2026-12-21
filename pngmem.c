/* pngmem.c - stub functions for memory allocation
 *
 * Copyright (c) 2018-2026 Cosmin Truta
 * Copyright (c) 1998-2002,2004,2006-2014,2016 Glenn Randers-Pehrson
 * Copyright (c) 1996-1997 Andreas Dilger
 * Copyright (c) 1995-1996 Guy Eric Schalnat, Group 42, Inc.
 *
 * This code is released under the libpng license.
 * For conditions of distribution and use, see the disclaimer
 * and license in png.h
 *
 * This file provides a location for all memory allocation.  Users who
 * need special memory handling are expected to supply replacement
 * functions for png_malloc() and png_free(), and to use
 * png_create_read_struct_2() and png_create_write_struct_2() to
 * identify the replacement functions.
 */

#include "pngpriv.h"

#if defined(PNG_READ_SUPPORTED) || defined(PNG_WRITE_SUPPORTED)
/* Free a png_struct */
void /* PRIVATE */
png_destroy_png_struct(png_struct *png_ptr)
{
   if (png_ptr != NULL)
   {
      /* png_free might call png_error and may certainly call
       * png_get_mem_ptr, so fake a temporary png_struct to support this.
       */
      png_struct dummy_struct;
      PNG_UNSAFE_BEGIN dummy_struct = *png_ptr; PNG_UNSAFE_END; /* fake struct solely to carry allocator callbacks while freeing */
      PNG_MEMSET_TO(png_ptr, 0, (sizeof *png_ptr));
      PNG_UNSAFE_BEGIN png_free(&dummy_struct, png_ptr); PNG_UNSAFE_END; /* opaque void* free; arg is a live libpng allocation, freed exactly once */

#     ifdef PNG_SETJMP_SUPPORTED
         /* We may have a jmp_buf left to deallocate. */
         png_free_jmpbuf(&dummy_struct);
#     endif
   }
}

/* Allocate memory and set it to zero. */
PNG_FUNCTION(void *_Nullable,
png_calloc,(const png_struct *png_ptr, size_t size),
    PNG_ALLOCATED)
{
   void * PNG_SINGLE ret;

   ret = png_malloc(png_ptr, size);

   if (ret != NULL)
      PNG_MEMSET_TO(ret, 0, size);

   PNG_UNSAFE_BEGIN return ret; PNG_UNSAFE_END; /* png_malloc may return NULL (png_ptr == NULL) */
}

/* png_malloc_base, an internal function added at libpng 1.6.0, does the work of
 * allocating memory, taking into account PNG_USER_MEM_SUPPORTED.
 * Checking and error handling must happen outside this routine; it returns NULL
 * if the allocation cannot be done (for any reason.)
 */
PNG_FUNCTION(void *_Nullable /* PRIVATE */,
png_malloc_base,(const png_struct *png_ptr, size_t size),
    PNG_ALLOCATED)
{
#  ifdef PNG_USER_MEM_SUPPORTED
      if (png_ptr != NULL)
      {
#ifdef __SAFE_C__
         png_malloc_ptr fn = png_malloc_fn_of(png_ptr);
         if (fn != NULL)
            PNG_UNSAFE_BEGIN return fn(png_constcast(png_struct *, png_ptr), size); PNG_UNSAFE_END; /* png_constcast: user allocator API takes non-const png_struct* */
#else
         if (png_ptr->malloc_fn != NULL)
            PNG_UNSAFE_BEGIN return png_ptr->malloc_fn(png_constcast(png_struct *,png_ptr), size); PNG_UNSAFE_END; /* png_constcast: user allocator API takes non-const png_struct* */
#endif
      }
#  else
      PNG_UNUSED(png_ptr)
#  endif

   /* Use the system malloc */
   return malloc(size); /* malloc may return NULL */
}

#if defined(PNG_TEXT_SUPPORTED) || defined(PNG_sPLT_SUPPORTED) ||\
   defined(PNG_STORE_UNKNOWN_CHUNKS_SUPPORTED)
/* This is really here only to work round a spurious warning in GCC 4.6 and 4.7
 * that arises because of the checks in png_realloc_array that are repeated in
 * png_malloc_array.
 */
static void *_Nullable
png_malloc_array_checked(const png_struct *png_ptr, int nelements,
    size_t element_size)
{
   size_t req = (size_t)nelements; /* known to be > 0 */

   if (req <= PNG_SIZE_MAX/element_size)
      return png_malloc_base(png_ptr, req * element_size);

   /* The failure case when the request is too large */
   return NULL; /* allocator may fail */
}

PNG_FUNCTION(void *_Nullable /* PRIVATE */,
png_malloc_array,(const png_struct *png_ptr, int nelements,
    size_t element_size),
    PNG_ALLOCATED)
{
   if (nelements <= 0 || element_size == 0)
      png_error(png_ptr, "internal error: array alloc");

   return png_malloc_array_checked(png_ptr, nelements, element_size); /* may be NULL */
}

PNG_FUNCTION(void *_Nullable /* PRIVATE */,
png_realloc_array,(const png_struct *png_ptr, const void * PNG_NULLABLE old_array,
    int old_elements, int add_elements, size_t element_size),
    PNG_ALLOCATED)
{
   /* These are internal errors: */
   if (add_elements <= 0 || element_size == 0 || old_elements < 0 ||
      (old_array == NULL && old_elements > 0))
      png_error(png_ptr, "internal error: array realloc");

   /* Check for overflow on the elements count (so the caller does not have to
    * check.)
    */
   if (add_elements <= INT_MAX - old_elements)
   {
      void * PNG_SINGLE new_array = png_malloc_array_checked(png_ptr,
          old_elements+add_elements, element_size);

      if (new_array != NULL)
      {
         /* Because png_malloc_array worked the size calculations below cannot
          * overflow.
          */
         if (old_elements > 0)
         {
            /* old_array is nonnull here: the validation above rejected
             * (old_array == NULL && old_elements > 0) with png_error. */
            PNG_MEMCPY_TO(new_array, old_array, element_size*(unsigned)old_elements); /* Trusts: old_array holds element_size*old_elements bytes (validated above) */
         }

#ifdef __SAFE_C__
         char * __bidi_indexable buf;
#else
         char *buf;
#endif
         PNG_UNSAFE_BEGIN buf = __unsafe_forge_bidi_indexable(char *, new_array, element_size*(unsigned)(old_elements+add_elements)); PNG_UNSAFE_END; /* fresh allocation, size checked above */
         memset(buf + element_size*(unsigned)old_elements, 0, element_size*(unsigned)add_elements);

         return new_array;
      }
   }

   return NULL; /* allocator may fail */ /* error */
}
#endif /* TEXT || sPLT || STORE_UNKNOWN_CHUNKS */

/* Various functions that have different error handling are derived from this.
 * png_malloc always exists, but if PNG_USER_MEM_SUPPORTED is defined a separate
 * function png_malloc_default is also provided.
 */
PNG_FUNCTION(void *_Nullable,
png_malloc,(const png_struct *png_ptr, size_t size),
    PNG_ALLOCATED)
{
   void * PNG_SINGLE ret;

   if (png_ptr == NULL)
      PNG_UNSAFE_BEGIN return NULL; PNG_UNSAFE_END; /* documented: NULL when png_ptr is NULL */

   ret = png_malloc_base(png_ptr, size);

   if (ret == NULL)
       png_error(png_ptr, "Out of memory"); /* 'm' means png_malloc */

   PNG_UNSAFE_BEGIN return ret; PNG_UNSAFE_END; /* declared nonnull; NULL only via the png_ptr == NULL path above */
}

#ifdef PNG_USER_MEM_SUPPORTED
PNG_FUNCTION(void *_Nullable,
png_malloc_default,(const png_struct *png_ptr, size_t size),
    PNG_ALLOCATED PNG_DEPRECATED)
{
   void * PNG_SINGLE ret;

   if (png_ptr == NULL)
      PNG_UNSAFE_BEGIN return NULL; PNG_UNSAFE_END; /* documented: NULL when png_ptr is NULL */

   /* Passing 'NULL' here bypasses the application provided memory handler. */
   ret = png_malloc_base(NULL/*use malloc*/, size);

   if (ret == NULL)
      png_error(png_ptr, "Out of Memory"); /* 'M' means png_malloc_default */

   PNG_UNSAFE_BEGIN return ret; PNG_UNSAFE_END; /* declared nonnull; NULL only via the png_ptr == NULL path above */
}
#endif /* USER_MEM */

/* This function was added at libpng version 1.2.3.  The png_malloc_warn()
 * function will issue a png_warning and return NULL instead of issuing a
 * png_error, if it fails to allocate the requested memory.
 */
PNG_FUNCTION(void *_Nullable,
png_malloc_warn,(const png_struct *png_ptr, size_t size),
    PNG_ALLOCATED)
{
   if (png_ptr != NULL)
   {
      void * PNG_SINGLE ret = png_malloc_base(png_ptr, size);

      if (ret != NULL)
         PNG_UNSAFE_BEGIN return ret; PNG_UNSAFE_END; /* may be NULL */

      png_warning(png_ptr, "Out of memory");
   }

   PNG_UNSAFE_BEGIN return NULL; PNG_UNSAFE_END; /* documented: png_malloc_warn returns NULL on failure */
}

/* Free a pointer allocated by png_malloc().  If ptr is NULL, return
 * without taking any action.
 */
void
png_free(const png_struct *png_ptr, void * PNG_NULLABLE ptr)
{
   if (png_ptr == NULL || ptr == NULL)
      return;

#ifdef PNG_USER_MEM_SUPPORTED
   if (png_ptr->free_fn != NULL)
#ifdef __SAFE_C__
      /* No trailing semicolon: under __SAFE_C__ the __unsafe block IS the
       * if-body and the else below must attach to it. */
      PNG_UNSAFE_BEGIN png_ptr->free_fn(png_constcast(png_struct *,png_ptr), ptr); PNG_UNSAFE_END /* png_constcast: user allocator API takes non-const png_struct* */
#else
      png_ptr->free_fn(png_constcast(png_struct *,png_ptr), ptr);
#endif

   else
      png_free_default(png_ptr, ptr);
}

PNG_FUNCTION(void,
png_free_default,(const png_struct *png_ptr, void * PNG_NULLABLE ptr),
    PNG_DEPRECATED)
{
   if (png_ptr == NULL || ptr == NULL)
      return;
#endif /* USER_MEM */

   free(ptr);
}

#ifdef PNG_USER_MEM_SUPPORTED
/* This function is called when the application wants to use another method
 * of allocating and freeing memory.
 */
void
png_set_mem_fn(png_struct *png_ptr, void * PNG_NULLABLE mem_ptr,
    png_malloc_ptr PNG_NULLABLE malloc_fn, png_free_ptr PNG_NULLABLE free_fn)
{
   if (png_ptr != NULL)
   {
      png_ptr->mem_ptr = mem_ptr;
      png_ptr->malloc_fn = malloc_fn;
      png_ptr->free_fn = free_fn;
   }
}

/* This function returns a pointer to the mem_ptr associated with the user
 * functions.  The application should free any memory associated with this
 * pointer before png_write_destroy and png_read_destroy are called.
 */
void *_Nullable
png_get_mem_ptr(const png_struct *png_ptr)
{
   if (png_ptr == NULL)
      return NULL; /* allocator may fail */

   return png_ptr->mem_ptr; /* may be NULL */
}
#endif /* USER_MEM */
#endif /* READ || WRITE */
