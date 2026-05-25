#include <isa.h>
#include <memory/vaddr.h>
#include <regex.h>

enum {
  TK_NOTYPE = 256,
  TK_EQ,
  TK_NEQ,
  TK_AND,
  TK_NUM,
  TK_HEX,
  TK_REG,
  TK_DEREF,
};

static struct rule {
  const char *regex;
  int token_type;
} rules[] = {
  {" +",                 TK_NOTYPE},
  {"0[xX][0-9a-fA-F]+", TK_HEX},
  {"[0-9]+",             TK_NUM},
  {"\\$[a-z][a-z0-9]*", TK_REG},
  {"==",                 TK_EQ},
  {"!=",                 TK_NEQ},
  {"&&",                 TK_AND},
  {"\\+",                '+'},
  {"-",                  '-'},
  {"\\*",                '*'},
  {"/",                  '/'},
  {"\\(",                '('},
  {"\\)",                ')'},
};

#define NR_REGEX ARRLEN(rules)
static regex_t re[NR_REGEX] = {};

void init_regex() {
  int i;
  char error_msg[128];
  int ret;
  for (i = 0; i < NR_REGEX; i++) {
    ret = regcomp(&re[i], rules[i].regex, REG_EXTENDED);
    if (ret != 0) {
      regerror(ret, &re[i], error_msg, 128);
      panic("regex compilation failed: %s\n%s", error_msg, rules[i].regex);
    }
  }
}

typedef struct token {
  int type;
  char str[32];
} Token;

static Token tokens[32] __attribute__((used)) = {};
static int nr_token __attribute__((used)) = 0;

static bool make_token(char *e) {
  int position = 0;
  int i;
  regmatch_t pmatch;
  nr_token = 0;

  while (e[position] != '\0') {
    for (i = 0; i < NR_REGEX; i++) {
      if (regexec(&re[i], e + position, 1, &pmatch, 0) == 0 && pmatch.rm_so == 0) {
        char *substr_start = e + position;
        int substr_len = pmatch.rm_eo;
        position += substr_len;

        switch (rules[i].token_type) {
          case TK_NOTYPE:
            break;
          default:
            tokens[nr_token].type = rules[i].token_type;
            if (substr_len > 31) substr_len = 31;
            strncpy(tokens[nr_token].str, substr_start, substr_len);
            tokens[nr_token].str[substr_len] = '\0';
            nr_token++;
            break;
        }
        break;
      }
    }

    if (i == NR_REGEX) {
      printf("no match at position %d\n%s\n%*.s^\n", position, e, position, "");
      return false;
    }
  }
  return true;
}

static bool check_parentheses(int p, int q) {
  if (tokens[p].type != '(' || tokens[q].type != ')') return false;
  int cnt = 0;
  for (int i = p; i <= q; i++) {
    if (tokens[i].type == '(') cnt++;
    else if (tokens[i].type == ')') cnt--;
    if (cnt == 0 && i < q) return false;
  }
  return cnt == 0;
}

static int find_main_op(int p, int q) {
  int op = -1;
  int cnt = 0;
  for (int i = p; i <= q; i++) {
    if (tokens[i].type == '(') { cnt++; continue; }
    if (tokens[i].type == ')') { cnt--; continue; }
    if (cnt != 0) continue;
    // 优先级从低到高：&& > == != > + - > * /
    if (tokens[i].type == TK_AND) {
      op = i;
    } else if ((tokens[i].type == TK_EQ || tokens[i].type == TK_NEQ) && op != -1 && tokens[op].type != TK_AND) {
      op = i;
    } else if ((tokens[i].type == '+' || tokens[i].type == '-') && op != -1 && tokens[op].type != TK_AND && tokens[op].type != TK_EQ && tokens[op].type != TK_NEQ) {
      op = i;
    } else if ((tokens[i].type == '*' || tokens[i].type == '/') && op == -1) {
      op = i;
    } else if (tokens[i].type == TK_AND) {
      op = i;
    } else if (tokens[i].type == TK_EQ || tokens[i].type == TK_NEQ) {
      op = i;
    } else if (tokens[i].type == '+' || tokens[i].type == '-') {
      op = i;
    } else if (tokens[i].type == '*' || tokens[i].type == '/') {
      op = i;
    }
  }
  return op;
}

static word_t eval(int p, int q, bool *success) {
  if (p > q) { *success = false; return 0; }

  if (p == q) {
    // 单个token：数字或寄存器
    if (tokens[p].type == TK_NUM) {
      return strtoul(tokens[p].str, NULL, 10);
    } else if (tokens[p].type == TK_HEX) {
      return strtoul(tokens[p].str, NULL, 16);
    } else if (tokens[p].type == TK_REG) {
      bool ok = true;
      word_t val = isa_reg_str2val(tokens[p].str + 1, &ok); // +1跳过'$'
      if (!ok) { *success = false; return 0; }
      return val;
    }
    *success = false;
    return 0;
  }

  // 单目运算符：解引用 *
  if (tokens[p].type == TK_DEREF) {
    word_t addr = eval(p + 1, q, success);
    if (!*success) return 0;
    return vaddr_read(addr, 4);
  }

  if (check_parentheses(p, q)) {
    return eval(p + 1, q - 1, success);
  }

  int op = find_main_op(p, q);
  if (op == -1) { *success = false; return 0; }

  word_t lval = eval(p, op - 1, success);
  if (!*success) return 0;
  word_t rval = eval(op + 1, q, success);
  if (!*success) return 0;

  switch (tokens[op].type) {
    case '+': return lval + rval;
    case '-': return lval - rval;
    case '*': return lval * rval;
    case '/':
      if (rval == 0) { *success = false; return 0; }
      return lval / rval;
    case TK_EQ:  return lval == rval;
    case TK_NEQ: return lval != rval;
    case TK_AND: return lval && rval;
    default: *success = false; return 0;
  }
}

word_t expr(char *e, bool *success) {
  if (!make_token(e)) {
    *success = false;
    return 0;
  }

  // 标记单目*为TK_DEREF
  for (int i = 0; i < nr_token; i++) {
    if (tokens[i].type == '*' && (i == 0 || tokens[i-1].type == '+' ||
        tokens[i-1].type == '-' || tokens[i-1].type == '*' ||
        tokens[i-1].type == '/' || tokens[i-1].type == '(')) {
      tokens[i].type = TK_DEREF;
    }
  }

  *success = true;
  return eval(0, nr_token - 1, success);
}
