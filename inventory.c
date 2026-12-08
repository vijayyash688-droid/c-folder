#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Inventory & Product Search System
 * Data structure: linked list for the inventory, BST for ID lookup.
 * Data file: inventory.txt (tab-separated; generated beside the program).
 */

#define NAME_LEN 80
#define CATEGORY_LEN 60
#define FILE_NAME "inventory.txt"
#define INPUT_LEN 256

typedef struct Product {
    int id;
    char name[NAME_LEN];
    char category[CATEGORY_LEN];
    double price;
    int quantity;
    struct Product *next;
} Product;

typedef struct TreeNode {
    Product *product;
    struct TreeNode *left;
    struct TreeNode *right;
} TreeNode;

static Product *inventory = NULL;
static TreeNode *id_index = NULL;
static int data_changed = 0;

static void trim_newline(char *s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r')) s[--n] = '\0';
}

static int read_line(const char *prompt, char *buffer, size_t size) {
    int ch;
    printf("%s", prompt);
    if (!fgets(buffer, (int)size, stdin)) return 0;
    if (!strchr(buffer, '\n') && !feof(stdin)) {
        while ((ch = getchar()) != '\n' && ch != EOF) { }
        printf("Input was too long. Please try again.\n");
        return -1;
    }
    trim_newline(buffer);
    return 1;
}

static int read_int(const char *prompt, int *value) {
    char line[INPUT_LEN], *end;
    long parsed;
    int result = read_line(prompt, line, sizeof line);
    if (result <= 0) return result;
    errno = 0;
    parsed = strtol(line, &end, 10);
    while (isspace((unsigned char)*end)) ++end;
    if (line[0] == '\0' || *end || errno == ERANGE || parsed < INT_MIN || parsed > INT_MAX) {
        printf("Please enter a whole number.\n");
        return -1;
    }
    *value = (int)parsed;
    return 1;
}

static int read_double(const char *prompt, double *value) {
    char line[INPUT_LEN], *end;
    double parsed;
    int result = read_line(prompt, line, sizeof line);
    if (result <= 0) return result;
    errno = 0;
    parsed = strtod(line, &end);
    while (isspace((unsigned char)*end)) ++end;
    if (line[0] == '\0' || *end || errno == ERANGE || parsed < 0.0 || parsed > 1e12) {
        printf("Please enter a valid non-negative price.\n");
        return -1;
    }
    *value = parsed;
    return 1;
}

static int contains_delimiter(const char *s) {
    return strchr(s, '\t') || strchr(s, '\n') || strchr(s, '\r');
}

static int equal_text(const char *a, const char *b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        ++a; ++b;
    }
    return *a == '\0' && *b == '\0';
}

static int compare_text(const char *a, const char *b) {
    while (*a && *b) {
        int ca = tolower((unsigned char)*a), cb = tolower((unsigned char)*b);
        if (ca != cb) return ca < cb ? -1 : 1;
        ++a; ++b;
    }
    return (*a != '\0') - (*b != '\0');
}

static int contains_text(const char *text, const char *query) {
    size_t qlen = strlen(query), i, j;
    if (qlen == 0) return 1;
    for (i = 0; text[i]; ++i) {
        for (j = 0; j < qlen && text[i + j] &&
             tolower((unsigned char)text[i + j]) == tolower((unsigned char)query[j]); ++j) { }
        if (j == qlen) return 1;
    }
    return 0;
}

static TreeNode *bst_insert(TreeNode *root, Product *product) {
    if (!root) {
        TreeNode *node = (TreeNode *)malloc(sizeof *node);
        if (!node) { fprintf(stderr, "Out of memory.\n"); exit(EXIT_FAILURE); }
        node->product = product; node->left = node->right = NULL;
        return node;
    }
    if (product->id < root->product->id) root->left = bst_insert(root->left, product);
    else if (product->id > root->product->id) root->right = bst_insert(root->right, product);
    return root;
}

static Product *bst_find(TreeNode *root, int id) {
    while (root) {
        if (id == root->product->id) return root->product;
        root = id < root->product->id ? root->left : root->right;
    }
    return NULL;
}

static TreeNode *bst_min(TreeNode *root) {
    while (root && root->left) root = root->left;
    return root;
}

static TreeNode *bst_delete(TreeNode *root, int id) {
    TreeNode *replacement;
    if (!root) return NULL;
    if (id < root->product->id) root->left = bst_delete(root->left, id);
    else if (id > root->product->id) root->right = bst_delete(root->right, id);
    else {
        if (!root->left || !root->right) {
            replacement = root->left ? root->left : root->right;
            free(root);
            return replacement;
        }
        replacement = bst_min(root->right);
        root->product = replacement->product;
        root->right = bst_delete(root->right, replacement->product->id);
    }
    return root;
}

static void bst_free(TreeNode *root) {
    if (!root) return;
    bst_free(root->left); bst_free(root->right); free(root);
}

static int save_inventory(void) {
    FILE *file = fopen(FILE_NAME, "w");
    Product *p;
    if (!file) { perror("Could not save inventory"); return 0; }
    for (p = inventory; p; p = p->next) {
        if (fprintf(file, "%d\t%s\t%s\t%.2f\t%d\n", p->id, p->name,
                    p->category, p->price, p->quantity) < 0) {
            perror("Could not write inventory"); fclose(file); return 0;
        }
    }
    if (fclose(file) != 0) { perror("Could not close inventory file"); return 0; }
    data_changed = 0;
    return 1;
}

static void append_loaded(Product *p) {
    Product **tail = &inventory;
    while (*tail) tail = &(*tail)->next;
    *tail = p;
}

static void load_inventory(void) {
    FILE *file = fopen(FILE_NAME, "r");
    char line[INPUT_LEN];
    if (!file) {
        if (errno != ENOENT) perror("Could not open inventory file");
        return;
    }
    while (fgets(line, sizeof line, file)) {
        Product *p = (Product *)calloc(1, sizeof *p);
        char *id, *name, *category, *price, *quantity;
        if (!p) { fprintf(stderr, "Out of memory.\n"); fclose(file); exit(EXIT_FAILURE); }
        trim_newline(line);
        id = strtok(line, "\t");
        name = strtok(NULL, "\t");
        category = strtok(NULL, "\t");
        price = strtok(NULL, "\t");
        quantity = strtok(NULL, "\t");
        if (!id || !name || !category || !price || !quantity ||
            strlen(name) >= NAME_LEN || strlen(category) >= CATEGORY_LEN) {
            free(p); fprintf(stderr, "Skipped an invalid row in %s.\n", FILE_NAME); continue;
        }
        p->id = (int)strtol(id, NULL, 10);
        p->price = strtod(price, NULL);
        p->quantity = (int)strtol(quantity, NULL, 10);
        if (p->id <= 0 || p->price < 0 || p->quantity < 0 || bst_find(id_index, p->id)) {
            free(p); fprintf(stderr, "Skipped an invalid or duplicate product in %s.\n", FILE_NAME); continue;
        }
        strcpy(p->name, name);
        strcpy(p->category, category);
        append_loaded(p);
        id_index = bst_insert(id_index, p);
    }
    fclose(file);
}

static void print_header(void) {
    printf("\n%-8s %-28s %-20s %12s %10s\n", "ID", "NAME", "CATEGORY", "PRICE", "STOCK");
    printf("-------------------------------------------------------------------------------\n");
}

static void print_product(const Product *p) {
    printf("%-8d %-28.28s %-20.20s %12.2f %10d\n",
           p->id, p->name, p->category, p->price, p->quantity);
}

static int count_products(void) {
    int count = 0;
    Product *p;
    for (p = inventory; p; p = p->next) ++count;
    return count;
}

static void list_products(void) {
    Product *p;
    if (!inventory) { printf("Inventory is empty.\n"); return; }
    print_header();
    for (p = inventory; p; p = p->next) print_product(p);
    printf("\nTotal products: %d\n", count_products());
}

static void add_product(void) {
    Product *p = (Product *)calloc(1, sizeof *p);
    Product **tail;
    int result;
    if (!p) { fprintf(stderr, "Out of memory.\n"); return; }
    for (;;) {
        result = read_int("Product ID (positive whole number): ", &p->id);
        if (result == 0) { free(p); return; }
        if (result < 0) continue;
        if (p->id <= 0) { printf("ID must be positive.\n"); continue; }
        if (bst_find(id_index, p->id)) { printf("That ID is already in use.\n"); continue; }
        break;
    }
    for (;;) {
        result = read_line("Product name: ", p->name, sizeof p->name);
        if (result == 0) { free(p); return; }
        if (result < 0) continue;
        if (!p->name[0] || contains_delimiter(p->name)) { printf("Name cannot be blank or contain tabs.\n"); continue; }
        break;
    }
    for (;;) {
        result = read_line("Category: ", p->category, sizeof p->category);
        if (result == 0) { free(p); return; }
        if (result < 0) continue;
        if (!p->category[0] || contains_delimiter(p->category)) { printf("Category cannot be blank or contain tabs.\n"); continue; }
        break;
    }
    for (;;) {
        result = read_double("Price: ", &p->price);
        if (result == 0) { free(p); return; }
        if (result > 0) break;
    }
    for (;;) {
        result = read_int("Quantity in stock: ", &p->quantity);
        if (result == 0) { free(p); return; }
        if (result < 0) continue;
        if (p->quantity < 0) { printf("Quantity cannot be negative.\n"); continue; }
        break;
    }
    p->next = NULL;
    tail = &inventory;
    while (*tail) tail = &(*tail)->next;
    *tail = p;
    id_index = bst_insert(id_index, p);
    data_changed = 1;
    if (save_inventory()) printf("Product added and saved.\n");
    else printf("Product added in memory, but saving failed.\n");
}

static void search_by_id(void) {
    int id, result = read_int("Enter product ID: ", &id);
    Product *p;
    if (result <= 0) return;
    p = bst_find(id_index, id);
    if (!p) { printf("No product found with ID %d.\n", id); return; }
    print_header(); print_product(p);
}

static void search_by_text(int by_category) {
    char query[INPUT_LEN];
    Product *p;
    int found = 0;
    int result = read_line(by_category ? "Category contains: " : "Product name contains: ", query, sizeof query);
    if (result <= 0 || !query[0]) return;
    for (p = inventory; p; p = p->next) {
        if (contains_text(by_category ? p->category : p->name, query)) {
            if (!found) print_header();
            print_product(p); found = 1;
        }
    }
    if (!found) printf("No matching products found.\n");
}

static void update_product(void) {
    int id, result = read_int("Enter ID of product to update: ", &id);
    Product *p;
    char name[NAME_LEN], category[CATEGORY_LEN], price_text[INPUT_LEN], quantity_text[INPUT_LEN];
    double price;
    int quantity;
    if (result <= 0) return;
    p = bst_find(id_index, id);
    if (!p) { printf("Product not found.\n"); return; }
    strcpy(name, p->name);
    strcpy(category, p->category);
    price = p->price;
    quantity = p->quantity;
    printf("Press Enter to keep the current value.\n");
    printf("Current name: %s\n", p->name);
    result = read_line("New name: ", name, sizeof name);
    if (result <= 0) return;
    if (name[0]) {
        if (contains_delimiter(name)) { printf("Name cannot contain tabs. Update cancelled.\n"); return; }
        /* Keep the proposed value locally until every field is validated. */
    }
    printf("Current category: %s\n", p->category);
    result = read_line("New category: ", category, sizeof category);
    if (result <= 0) return;
    if (category[0]) {
        if (contains_delimiter(category)) { printf("Category cannot contain tabs. Update cancelled.\n"); return; }
        /* Keep the proposed value locally until every field is validated. */
    }
    printf("Current price: %.2f\n", p->price);
    result = read_line("New price (blank to keep): ", price_text, sizeof price_text);
    if (result <= 0) return;
    if (price_text[0]) {
        char *end;
        errno = 0;
        price = strtod(price_text, &end);
        while (isspace((unsigned char)*end)) ++end;
        if (*end || errno == ERANGE || price < 0.0 || price > 1e12) {
            printf("Invalid price; update cancelled.\n"); return;
        }
    }
    printf("Current quantity: %d\n", p->quantity);
    result = read_line("New quantity (blank to keep): ", quantity_text, sizeof quantity_text);
    if (result <= 0) return;
    if (quantity_text[0]) {
        char *end;
        long parsed = strtol(quantity_text, &end, 10);
        while (isspace((unsigned char)*end)) ++end;
        if (*end || parsed < 0 || parsed > INT_MAX) { printf("Invalid quantity; update cancelled.\n"); return; }
        quantity = (int)parsed;
    }
    strcpy(p->name, name);
    strcpy(p->category, category);
    p->price = price;
    p->quantity = quantity;
    data_changed = 1;
    if (save_inventory()) printf("Product updated and saved.\n");
    else printf("Product updated in memory, but saving failed.\n");
}

static void delete_product(void) {
    int id, result = read_int("Enter ID of product to delete: ", &id);
    Product **link = &inventory, *removed;
    if (result <= 0) return;
    while (*link && (*link)->id != id) link = &(*link)->next;
    if (!*link) { printf("Product not found.\n"); return; }
    removed = *link;
    *link = removed->next;
    id_index = bst_delete(id_index, id);
    free(removed);
    data_changed = 1;
    if (save_inventory()) printf("Product deleted and saved.\n");
    else printf("Product deleted in memory, but saving failed.\n");
}

static int sort_field = 0;
static int sort_direction = 1;

static int compare_products(const void *left, const void *right) {
    const Product *a = *(const Product * const *)left;
    const Product *b = *(const Product * const *)right;
    int result = 0;
    switch (sort_field) {
        case 1: result = (a->id > b->id) - (a->id < b->id); break;
        case 2: result = compare_text(a->name, b->name); break;
        case 3: result = (a->price > b->price) - (a->price < b->price); break;
        case 4: result = (a->quantity > b->quantity) - (a->quantity < b->quantity); break;
        default: result = compare_text(a->category, b->category); break;
    }
    return sort_direction * result;
}

static void sort_products(void) {
    Product *p, **items;
    int count = count_products(), field, direction;
    if (!count) { printf("Inventory is empty.\n"); return; }
    printf("Sort by: 1) ID  2) Name  3) Price  4) Quantity  5) Category\n");
    if (read_int("Choice: ", &field) <= 0 || field < 1 || field > 5) { printf("Invalid choice.\n"); return; }
    if (read_int("Order: 1) Ascending  2) Descending: ", &direction) <= 0 || (direction != 1 && direction != 2)) {
        printf("Invalid order.\n"); return;
    }
    items = (Product **)malloc((size_t)count * sizeof *items);
    if (!items) { fprintf(stderr, "Out of memory.\n"); return; }
    p = inventory;
    for (int i = 0; i < count; ++i) { items[i] = p; p = p->next; }
    sort_field = field; sort_direction = direction == 1 ? 1 : -1;
    qsort(items, (size_t)count, sizeof *items, compare_products);
    print_header();
    for (int i = 0; i < count; ++i) print_product(items[i]);
    free(items);
}

static void free_all(void) {
    Product *p = inventory;
    while (p) { Product *next = p->next; free(p); p = next; }
    inventory = NULL;
    bst_free(id_index); id_index = NULL;
}

int main(void) {
    int choice, running = 1;
    load_inventory();
    printf("==========================================\n");
    printf("   INVENTORY & PRODUCT SEARCH SYSTEM\n");
    printf("==========================================\n");
    while (running) {
        printf("\n1. Add product\n2. List all products\n3. Search by ID\n");
        printf("4. Search by name\n5. Search by category\n6. Update product\n");
        printf("7. Delete product\n8. Sort and display\n9. Save inventory\n0. Save and exit\n");
        if (read_int("Choose an option: ", &choice) <= 0) break;
        switch (choice) {
            case 1: add_product(); break;
            case 2: list_products(); break;
            case 3: search_by_id(); break;
            case 4: search_by_text(0); break;
            case 5: search_by_text(1); break;
            case 6: update_product(); break;
            case 7: delete_product(); break;
            case 8: sort_products(); break;
            case 9: if (save_inventory()) printf("Inventory saved to %s.\n", FILE_NAME); break;
            case 0:
                if (data_changed && !save_inventory()) printf("Save failed; data remains only in memory.\n");
                running = 0; break;
            default: printf("Choose a number from 0 to 9.\n");
        }
    }
    if (data_changed) save_inventory();
    free_all();
    printf("Goodbye.\n");
    return 0;
}
