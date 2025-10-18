// ds_combined.c
// Simple generic data-structures: singly linked list, dynamic array, basic hash table (string keys)
// Compact example in one file for easier testing.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void (*free_fn)(void*);
typedef int (*cmp_fn)(const void*, const void*);

// ---------------- Linked List ----------------
typedef struct Node {
    void *data;
    struct Node *next;
} Node;

typedef struct {
    Node *head;
    size_t size;
    free_fn freer;
} SList;

SList *slist_new(free_fn freer) {
    SList *l = malloc(sizeof(SList));
    l->head = NULL; l->size = 0; l->freer = freer;
    return l;
}

void slist_push_front(SList *l, void *data) {
    Node *n = malloc(sizeof(Node));
    n->data = data; n->next = l->head; l->head = n; l->size++;
}

void slist_for_each(SList *l, void (*fn)(void*)) {
    Node *cur = l->head;
    while(cur) { fn(cur->data); cur = cur->next; }
}

void slist_free(SList *l) {
    Node *cur = l->head;
    while(cur) {
        Node *n = cur; cur = cur->next;
        if (l->freer) l->freer(n->data);
        free(n);
    }
    free(l);
}

// ---------------- Dynamic Array ----------------
typedef struct {
    void **items;
    size_t size, cap;
    free_fn freer;
} DynArr;

DynArr *da_new(size_t cap, free_fn freer) {
    DynArr *a = malloc(sizeof(DynArr));
    a->cap = cap>0?cap:8; a->size = 0; a->items = calloc(a->cap, sizeof(void*)); a->freer = freer;
    return a;
}
void da_push(DynArr *a, void *item) {
    if (a->size == a->cap) {
        a->cap *= 2;
        a->items = realloc(a->items, a->cap * sizeof(void*));
    }
    a->items[a->size++] = item;
}
void da_free(DynArr *a) {
    if (a->freer) for(size_t i=0;i<a->size;i++) a->freer(a->items[i]);
    free(a->items); free(a);
}

// ---------------- Simple Hash Table (string keys) ----------------
typedef struct KV {
    char *key; void *val; struct KV *next;
} KV;

typedef struct {
    KV **buckets; size_t nb; free_fn freer;
} HashMap;

static unsigned long hash_str(const char *s) {
    unsigned long h = 5381;
    int c;
    while ((c = *s++)) h = ((h << 5) + h) + c;
    return h;
}

HashMap *hm_new(size_t nbuckets, free_fn freer) {
    HashMap *h = malloc(sizeof(HashMap));
    h->nb = nbuckets>0?nbuckets:64;
    h->buckets = calloc(h->nb, sizeof(KV*));
    h->freer = freer;
    return h;
}

void hm_set(HashMap *h, const char *key, void *val) {
    unsigned long hv = hash_str(key) % h->nb;
    KV *cur = h->buckets[hv];
    while(cur) {
        if (strcmp(cur->key, key) == 0) {
            if (h->freer) h->freer(cur->val);
            cur->val = val;
            return;
        }
        cur = cur->next;
    }
    KV *n = malloc(sizeof(KV));
    n->key = strdup(key); n->val = val; n->next = h->buckets[hv]; h->buckets[hv] = n;
}

void *hm_get(HashMap *h, const char *key) {
    unsigned long hv = hash_str(key) % h->nb;
    KV *cur = h->buckets[hv];
    while(cur) {
        if (strcmp(cur->key, key) == 0) return cur->val;
        cur = cur->next;
    }
    return NULL;
}

void hm_free(HashMap *h) {
    for(size_t i=0;i<h->nb;i++) {
        KV *cur = h->buckets[i];
        while(cur) {
            KV *n = cur; cur = cur->next;
            free(n->key);
            if (h->freer) h->freer(n->val);
            free(n);
        }
    }
    free(h->buckets); free(h);
}

// ---------------- Demo ----------------
void print_int_ptr(void *p) {
    printf("%d\n", *(int*)p);
}
void int_free(void *p) { free(p); }

int main() {
    printf("=== SList demo ===\n");
    SList *l = slist_new(int_free);
    for(int i=1;i<=3;i++){
        int *v = malloc(sizeof(int)); *v = i*10;
        slist_push_front(l, v);
    }
    slist_for_each(l, print_int_ptr);
    slist_free(l);

    printf("=== DynArr demo ===\n");
    DynArr *a = da_new(4, int_free);
    for(int i=0;i<5;i++){
        int *v = malloc(sizeof(int)); *v = i+100;
        da_push(a, v);
    }
    for(size_t i=0;i<a->size;i++) print_int_ptr(a->items[i]);
    da_free(a);

    printf("=== HashMap demo ===\n");
    HashMap *hm = hm_new(16, int_free);
    for(int i=0;i<4;i++){
        char key[16]; sprintf(key,"k%d",i);
        int *v = malloc(sizeof(int)); *v = i*7;
        hm_set(hm, key, v);
    }
    int *x = hm_get(hm, "k2");
    if (x) printf("hm[k2] = %d\n", *x);
    hm_free(hm);

    return 0;
}
