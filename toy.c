// toy_lang.c
// Tiny interpreter: supports let <id> = expr; and print(expr);
// integer only. Lexer + recursive descent parser + evaluator.

#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

typedef enum { T_EOF, T_NUM, T_ID, T_PLUS, T_MINUS, T_MUL, T_DIV,
               T_LP, T_RP, T_SEMI, T_LET, T_EQ, T_PRINT, T_COMMA } TokenType;

typedef struct { TokenType type; char *lex; long val; } Token;

typedef struct {
    const char *src; size_t pos; Token cur;
} Lexer;

void token_free(Token *t) { if (t->lex) { free(t->lex); t->lex = NULL; } }

int starts_with(const char *s, const char *p) {
    return strncmp(s, p, strlen(p)) == 0;
}

void lexer_init(Lexer *L, const char *s) { L->src = s; L->pos = 0; L->cur.type = T_EOF; L->cur.lex = NULL; }

void lexer_skip_ws(Lexer *L) {
    const char *s = L->src;
    while (s[L->pos] && isspace((unsigned char)s[L->pos])) L->pos++;
}

Token lexer_next(Lexer *L) {
    token_free(&L->cur);
    lexer_skip_ws(L);
    const char *s = L->src;
    size_t i = L->pos;
    if (s[i] == '\0') { L->cur.type = T_EOF; L->cur.lex = NULL; return L->cur; }
    // identifiers / keywords
    if (isalpha((unsigned char)s[i]) || s[i] == '_') {
        size_t start = i;
        while (isalnum((unsigned char)s[i]) || s[i]=='_') i++;
        size_t len = i - start;
        char *lex = strndup(s + start, len);
        L->pos = i;
        if (strcmp(lex, "let") == 0) { L->cur.type = T_LET; free(lex); L->cur.lex = NULL; }
        else if (strcmp(lex, "print") == 0) { L->cur.type = T_PRINT; free(lex); L->cur.lex = NULL; }
        else { L->cur.type = T_ID; L->cur.lex = lex; }
        return L->cur;
    }
    // numbers
    if (isdigit((unsigned char)s[i])) {
        long v = 0;
        while (isdigit((unsigned char)s[i])) { v = v*10 + (s[i]-'0'); i++; }
        L->pos = i;
        L->cur.type = T_NUM; L->cur.val = v; L->cur.lex = NULL;
        return L->cur;
    }
    // single char tokens
    char c = s[i++]; L->pos = i;
    switch(c) {
        case '+': L->cur.type = T_PLUS; break;
        case '-': L->cur.type = T_MINUS; break;
        case '*': L->cur.type = T_MUL; break;
        case '/': L->cur.type = T_DIV; break;
        case '(': L->cur.type = T_LP; break;
        case ')': L->cur.type = T_RP; break;
        case ';': L->cur.type = T_SEMI; break;
        case ',': L->cur.type = T_COMMA; break;
        case '=': L->cur.type = T_EQ; break;
        default:
            fprintf(stderr, "Unknown char '%c'\n", c);
            L->cur.type = T_EOF;
            break;
    }
    return L->cur;
}

// Parser + AST
typedef enum { NODE_NUM, NODE_BINOP, NODE_VAR, NODE_ASSIGN, NODE_PRINT, NODE_SEQ } NodeType;
typedef struct Node {
    NodeType type;
    long val; // for num
    char *name; // for var
    int op; // for binop: '+', '-',...
    struct Node *left, *right;
    struct Node *next; // for sequence
} Node;

Node *node_num(long v) { Node *n = calloc(1,sizeof(Node)); n->type = NODE_NUM; n->val = v; return n; }
Node *node_var(const char *name) { Node *n = calloc(1,sizeof(Node)); n->type = NODE_VAR; n->name = strdup(name); return n; }
Node *node_bin(int op, Node *l, Node *r) { Node *n = calloc(1,sizeof(Node)); n->type = NODE_BINOP; n->op = op; n->left = l; n->right = r; return n; }
Node *node_assign(const char *name, Node *expr) { Node *n = calloc(1,sizeof(Node)); n->type = NODE_ASSIGN; n->name = strdup(name); n->left = expr; return n; }
Node *node_print(Node *expr) { Node *n = calloc(1,sizeof(Node)); n->type = NODE_PRINT; n->left = expr; return n; }
void node_free(Node *n) {
    if (!n) return;
    if (n->name) free(n->name);
    node_free(n->left); node_free(n->right); node_free(n->next);
    free(n);
}

typedef struct {
    Lexer *lx;
    Token cur;
} Parser;

void parser_next(Parser *P) { P->cur = lexer_next(P->lx); }

int accept(Parser *P, TokenType t) {
    if (P->cur.type == t) { parser_next(P); return 1; }
    return 0;
}
void expect(Parser *P, TokenType t, const char *msg) {
    if (P->cur.type != t) {
        fprintf(stderr, "Parse error: expected %s\n", msg);
        exit(1);
    }
    parser_next(P);
}

// forward
Node* parse_stmt(Parser *P);
Node* parse_expr(Parser *P);

Node* parse_factor(Parser *P) {
    if (P->cur.type == T_NUM) {
        long v = P->cur.val; parser_next(P); return node_num(v);
    }
    if (P->cur.type == T_ID) {
        char *name = strdup(P->cur.lex); parser_next(P);
        Node *n = node_var(name);
        free(name);
        return n;
    }
    if (accept(P, T_LP)) {
        Node *e = parse_expr(P);
        expect(P, T_RP, "')'");
        return e;
    }
    fprintf(stderr, "Unexpected token in factor\n"); exit(1);
}

Node* parse_term(Parser *P) {
    Node *n = parse_factor(P);
    while (P->cur.type == T_MUL || P->cur.type == T_DIV) {
        int op = (P->cur.type == T_MUL) ? '*' : '/';
        parser_next(P);
        Node *r = parse_factor(P);
        n = node_bin(op, n, r);
    }
    return n;
}

Node* parse_expr(Parser *P) {
    Node *n = parse_term(P);
    while (P->cur.type == T_PLUS || P->cur.type == T_MINUS) {
        int op = (P->cur.type == T_PLUS) ? '+' : '-';
        parser_next(P);
        Node *r = parse_term(P);
        n = node_bin(op, n, r);
    }
    return n;
}

Node* parse_stmt(Parser *P) {
    if (P->cur.type == T_LET) {
        parser_next(P);
        if (P->cur.type != T_ID) { fprintf(stderr,"expected id after let\n"); exit(1); }
        char *id = strdup(P->cur.lex);
        parser_next(P);
        expect(P, T_EQ, "'='");
        Node *expr = parse_expr(P);
        expect(P, T_SEMI, "';'");
        Node *n = node_assign(id, expr); free(id);
        return n;
    } else if (P->cur.type == T_PRINT) {
        parser_next(P);
        expect(P, T_LP, "'(' after print");
        Node *expr = parse_expr(P);
        expect(P, T_RP, "')'");
        expect(P, T_SEMI, "';'");
        return node_print(expr);
    } else if (P->cur.type == T_EOF) {
        return NULL;
    } else {
        fprintf(stderr, "Unknown statement start\n"); exit(1);
    }
}

// parse sequence of statements
Node* parse_all(Parser *P) {
    Node *head = NULL, *tail = NULL;
    while (P->cur.type != T_EOF) {
        Node *s = parse_stmt(P);
        if (!s) break;
        if (!head) head = tail = s;
        else { tail->next = s; tail = s; }
    }
    return head;
}

// Interpreter: simple symbol table
typedef struct {
    char *name; long val; struct Sym *next;
} Sym;
typedef Sym* SymTab;

void sym_set(SymTab *t, const char *name, long v) {
    for(Sym *s=*t; s; s=s->next) if (strcmp(s->name,name)==0) { s->val = v; return; }
    Sym *n = malloc(sizeof(Sym)); n->name = strdup(name); n->val = v; n->next = *t; *t = n;
}
int sym_get(SymTab t, const char *name, long *out) {
    for(Sym *s=t; s; s=s->next) if (strcmp(s->name,name)==0) { *out = s->val; return 1; }
    return 0;
}
void sym_free(SymTab t) {
    while(t) { Sym *n=t; t=t->next; free(n->name); free(n); }
}

long eval(Node *n, SymTab *st) {
    if (!n) return 0;
    switch(n->type) {
        case NODE_NUM: return n->val;
        case NODE_VAR: {
            long v; if (!sym_get(*st, n->name, &v)) { fprintf(stderr,"Undefined var %s\n", n->name); exit(1); }
            return v;
        }
        case NODE_BIN: {
            long L = eval(n->left, st);
            long R = eval(n->right, st);
            switch(n->op) {
                case '+': return L + R;
                case '-': return L - R;
                case '*': return L * R;
                case '/': if (R==0) { fprintf(stderr,"Division by zero\n"); exit(1);} return L / R;
            }
        } break;
        case NODE_ASSIGN: {
            long v = eval(n->left, st);
            sym_set(st, n->name, v);
            return v;
        }
        default: return 0;
    }
}

void run(Node *prog) {
    SymTab st = NULL;
    Node *cur = prog;
    while(cur) {
        if (cur->type == NODE_ASSIGN) {
            eval(cur, &st);
        } else if (cur->type == NODE_PRINT) {
            long v = eval(cur->left, &st);
            printf("%ld\n", v);
        } else {
            fprintf(stderr, "Unsupported top-level node\n");
        }
        cur = cur->next;
    }
    sym_free(st);
}

// --- driver: read file or REPL
char *read_file(const char *path) {
    FILE *f = fopen(path,"r"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long s = ftell(f); fseek(f,0,SEEK_SET);
    char *buf = malloc(s+1); fread(buf,1,s,f); buf[s]=0; fclose(f); return buf;
}

int main(int argc, char **argv) {
    char *src = NULL;
    if (argc >= 2) {
        src = read_file(argv[1]);
        if (!src) { fprintf(stderr,"Failed to open %s\n", argv[1]); return 1; }
        Lexer lx; lexer_init(&lx, src);
        Parser P; P.lx = &lx;
        parser_next(&P);
        Node *prog = parse_all(&P);
        run(prog);
        node_free(prog);
        free(src);
    } else {
        // REPL
        printf("toy-lang REPL. Type 'exit' to quit.\n");
        char line[1024];
        while (1) {
            printf("> ");
            if (!fgets(line, sizeof(line), stdin)) break;
            if (strncmp(line, "exit", 4) == 0) break;
            Lexer lx; lexer_init(&lx, line);
            Parser P; P.lx = &lx;
            parser_next(&P);
            Node *prog = parse_all(&P);
            if (prog) run(prog);
            node_free(prog);
        }
    }
    return 0;
}
