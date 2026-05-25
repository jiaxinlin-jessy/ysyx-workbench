#include "sdb.h"
#include <memory/vaddr.h>

#define NR_WP 32

typedef struct watchpoint {
  int NO;
  struct watchpoint *next;
  char expr[256];    // 保存表达式字符串
  word_t val;        // 上次求值的结果
} WP;

static WP wp_pool[NR_WP] = {};
static WP *head = NULL, *free_ = NULL;

void init_wp_pool() {
  int i;
  for (i = 0; i < NR_WP; i++) {
    wp_pool[i].NO = i;
    wp_pool[i].next = (i == NR_WP - 1 ? NULL : &wp_pool[i + 1]);
  }
  head = NULL;
  free_ = wp_pool;
}

// 从free_链表取一个节点，挂到head链表
bool new_wp(char *expression, word_t val, int *out_no) {
  if (free_ == NULL) {
    printf("No free watchpoint!\n");
    return NULL;
  }
  WP *wp = free_;
  free_ = free_->next;
  wp->next = head;
  head = wp;
  strncpy(wp->expr, expression, 255);
  wp->expr[255] = '\0';
  wp->val = val;
	*out_no = wp->NO;
  return true;
}

// 从head链表删除编号为NO的节点，还回free_链表
bool free_wp(int NO) {
  WP *prev = NULL;
  WP *cur = head;
  while (cur != NULL) {
    if (cur->NO == NO) {
      if (prev == NULL) head = cur->next;
      else prev->next = cur->next;
      cur->next = free_;
      free_ = cur;
      return true;
    }
    prev = cur;
    cur = cur->next;
  }
  return false;
}

// 打印所有激活的监视点
void print_wp() {
  WP *cur = head;
  if (cur == NULL) {
    printf("No watchpoints.\n");
    return;
  }
  printf("%-8s %s\n", "Num", "What");
  while (cur != NULL) {
    printf("%-8d %s\n", cur->NO, cur->expr);
    cur = cur->next;
  }
}

// 检查所有监视点，返回true表示有监视点触发（需要暂停）
bool check_wp() {
  WP *cur = head;
  bool triggered = false;
  while (cur != NULL) {
    bool success = true;
    word_t new_val = expr(cur->expr, &success);
    if (!success) {
      printf("Watchpoint %d: expr error\n", cur->NO);
    } else if (new_val != cur->val) {
      printf("Watchpoint %d: %s\n", cur->NO, cur->expr);
      printf("Old value = %u\n", cur->val);
      printf("New value = %u\n", new_val);
      cur->val = new_val;
      triggered = true;
    }
    cur = cur->next;
  }
  return triggered;
}
