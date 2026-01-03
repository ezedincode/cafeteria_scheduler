/**
 * Cafeteria Scheduling System - Linux/POSIX Multithreaded Version
 *
 * Features:
 * 1. Owner Control: Menu setup, Manual Job Completion.
 * 2. Background Timer: POSIX Thread counts time automatically.
 * 3. Thread Safety: Mutexes protect shared data.
 * 4. Automatic Aging: Weights update every 5 simulation minutes (5 real seconds).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>  // For sleep()
#include <pthread.h> // For POSIX threads and mutexes

// --- ANSI Color Codes for Styling ---
#define COLOR_RESET   "\033[0m"
#define COLOR_RED     "\033[1;31m"
#define COLOR_GREEN   "\033[1;32m"
#define COLOR_YELLOW  "\033[1;33m"
#define COLOR_BLUE    "\033[1;34m"
#define COLOR_MAGENTA "\033[1;35m"
#define COLOR_CYAN    "\033[1;36m"
#define COLOR_BOLD    "\033[1m"
#define COLOR_HEADER  "\033[44;37m" // Blue background, white text

#define MAX_WORKERS 20
#define MAX_MENU_ITEMS 20
#define MAX_ORDERS 200

// --- Synchronization ---
pthread_mutex_t g_lock;

// --- Data Structures ---

typedef struct {
    int id;
    char name[50];
    int initial_weight;    
    int prep_duration;     
} OrderType;

typedef struct {
    int id;                
    OrderType* type;       
    int arrival_time;      
    int current_weight;    
    int status;            // 0=Waiting, 1=Processing, 2=Done
} Order;

typedef struct {
    int id;
    bool is_busy;
    int current_order_id;
} Worker;

// --- Global State ---

volatile int g_current_time = 0;
volatile bool g_running = true;
int g_recalc_interval = 5; // Default 5 minutes

Worker g_workers[MAX_WORKERS];
int g_num_workers = 0;

OrderType g_menu[MAX_MENU_ITEMS];
int g_num_menu_items = 0;

Order g_orders[MAX_ORDERS];
int g_num_orders = 0;

// --- Helper Functions ---

void calculate_weight(Order* order) {
    if (order->status != 0) return;
    int waiting_time = g_current_time - order->arrival_time;
    order->current_weight = order->type->initial_weight + waiting_time;
}

void update_all_weights() {
    // NOTE: MUST BE CALLED WITHIN LOCK
    // Verbose log removed as per user request
    for (int i = 0; i < g_num_orders; i++) {
        if (g_orders[i].status == 0) {
            calculate_weight(&g_orders[i]);
        }
    }
}

int get_best_order_index() {
    // NOTE: MUST BE CALLED WITHIN LOCK
    int best_idx = -1;
    int max_w = -1;

    for (int i = 0; i < g_num_orders; i++) {
        if (g_orders[i].status == 0) {
            if (g_orders[i].current_weight > max_w) {
                max_w = g_orders[i].current_weight;
                best_idx = i;
            }
        }
    }
    return best_idx;
}

// --- CLI Helper Functions ---

void print_divider() {
    printf(COLOR_BLUE "+--------------------------------------------------------------+" COLOR_RESET "\n");
}

void print_header(const char* title) {
    print_divider();
    printf(COLOR_BLUE "|" COLOR_BOLD " %-60s " COLOR_RESET COLOR_BLUE "|" COLOR_RESET "\n", title);
    print_divider();
}

void print_table_header(const char* col1, const char* col2, const char* col3) {
    printf(COLOR_BLUE "|" COLOR_BOLD " %-5s | %-30s | %-16s " COLOR_RESET COLOR_BLUE "|" COLOR_RESET "\n", col1, col2, col3);
    printf(COLOR_BLUE "+-------+--------------------------------+------------------+" COLOR_RESET "\n");
}

// --- Logic ---

void dispatch_workers() {
    // NOTE: MUST BE CALLED WITHIN LOCK
    for (int w = 0; w < g_num_workers; w++) {
        if (!g_workers[w].is_busy) {
            int idx = get_best_order_index();
            if (idx != -1) {
                g_workers[w].is_busy = true;
                g_workers[w].current_order_id = g_orders[idx].id;
                g_orders[idx].status = 1; // Processing
                
                printf("\n" COLOR_GREEN "[DISPATCH]" COLOR_RESET " Time %03d | Worker " COLOR_CYAN "%d" COLOR_RESET " -> Order " COLOR_YELLOW "#%d" COLOR_RESET " (%s) [Priority: %d]\n> ",
                       g_current_time, g_workers[w].id, g_orders[idx].id, 
                       g_orders[idx].type->name, g_orders[idx].current_weight);
            }
        }
    }
}

// --- Background Thread ---

void* timer_thread(void* arg) {
    while (g_running) {
        // Sleep for 60 seconds, but check for exit every 1 second
        for(int i=0; i<60; i++) {
             if(!g_running) break;
             sleep(1); 
        }
        
        if(!g_running) break;
        
        pthread_mutex_lock(&g_lock);
        g_current_time++;
        
        // Use user-defined interval
        if (g_current_time % g_recalc_interval == 0) {
            update_all_weights();
        }
        
        pthread_mutex_unlock(&g_lock);
    }
    return NULL;
}

// --- Owner Actions ---

void worker_finish_job() {
    int wid;
    printf("\n" COLOR_BOLD "Enter Worker ID to Finish (1-%d): " COLOR_RESET, g_num_workers);
    scanf("%d", &wid);

    pthread_mutex_lock(&g_lock);

    // Find Worker
    bool found = false;
    for(int i=0; i<g_num_workers; i++) {
        if(g_workers[i].id == wid) {
            if(!g_workers[i].is_busy) {
                printf(COLOR_RED "[ERROR] Worker %d is already FREE." COLOR_RESET "\n", wid);
                pthread_mutex_unlock(&g_lock);
                return;
            }
            
            // Finish Job
            int oid = g_workers[i].current_order_id;
            for(int k=0; k<g_num_orders; k++) {
                if(g_orders[k].id == oid) {
                    g_orders[k].status = 2; // Done
                    printf(COLOR_MAGENTA "[COMPLETE]" COLOR_RESET " Worker " COLOR_CYAN "%d" COLOR_RESET " finished Order " COLOR_YELLOW "#%d" COLOR_RESET " (%s).\n", 
                           wid, oid, g_orders[k].type->name);
                    break;
                }
            }

            g_workers[i].is_busy = false;
            g_workers[i].current_order_id = -1;
            found = true;
            
            // Auto Dispatch Next Item
            dispatch_workers();
            break;
        }
    }

    pthread_mutex_unlock(&g_lock);
    if(!found) printf(COLOR_RED "[ERROR] Worker ID not found." COLOR_RESET "\n");
}

void place_order() {
    int item_id;
    printf(COLOR_BOLD "Select Menu Item ID: " COLOR_RESET);
    scanf("%d", &item_id);

    pthread_mutex_lock(&g_lock);

    if (item_id < 1 || item_id > g_num_menu_items) {
        printf(COLOR_RED "[ERROR] Invalid Menu ID." COLOR_RESET "\n");
        pthread_mutex_unlock(&g_lock);
        return;
    }

    Order* o = &g_orders[g_num_orders];
    o->id = g_num_orders + 1;
    o->type = &g_menu[item_id - 1]; 
    o->arrival_time = g_current_time;
    o->status = 0;
    
    calculate_weight(o);

    printf(COLOR_GREEN "[SUCCESS] Order #%d (%s) placed." COLOR_RESET " Initial Priority: %d\n", 
           o->id, o->type->name, o->current_weight);
    
    g_num_orders++;

    dispatch_workers();
    pthread_mutex_unlock(&g_lock);
}

void setup_cafeteria() {
    print_header("OWNER SETUP WIZARD");
    
    printf(COLOR_BOLD "Step 1: Workforce Configuration" COLOR_RESET "\n");
    printf("Enter number of Workers (Max %d): ", MAX_WORKERS);
    scanf("%d", &g_num_workers);
    if(g_num_workers > MAX_WORKERS) g_num_workers = MAX_WORKERS;

    // Reset workers
    for(int i=0; i<g_num_workers; i++) {
        g_workers[i].id = i+1;
        g_workers[i].is_busy = false;
    }
    printf(COLOR_GREEN ">> Registered %d workers." COLOR_RESET "\n\n", g_num_workers);

    printf(COLOR_BOLD "Step 2: Time Settings" COLOR_RESET "\n");
    printf("Enter Calculation Interval (minutes): ");
    scanf("%d", &g_recalc_interval);
    if (g_recalc_interval < 1) g_recalc_interval = 1;
    printf(COLOR_GREEN ">> Update interval set to %d minutes." COLOR_RESET "\n\n", g_recalc_interval);

    print_header("MENU REGISTRATION");
    printf("Enter number of Menu Items to register: ");
    int count;
    scanf("%d", &count);
    
    for(int i=0; i<count; i++) {
        OrderType* m = &g_menu[g_num_menu_items];
        m->id = g_num_menu_items + 1;
        
        printf("\n" COLOR_CYAN "[Item %d]" COLOR_RESET "\n", m->id);
        printf("  Name: ");
        scanf("%s", m->name);
        printf("  Initial Weight: ");
        scanf("%d", &m->initial_weight);
        m->prep_duration = 0; 
        
        g_num_menu_items++;
    }
    printf(COLOR_GREEN "\n>> Menu setup complete! (%d items registered)" COLOR_RESET "\n", g_num_menu_items);
}

void display_menu() {
    print_header("CAFETERIA MENU");
    print_table_header("ID", "Item Name", "Base Priority");
    
    for(int i=0; i<g_num_menu_items; i++) {
        printf(COLOR_BLUE "|" COLOR_RESET " %-5d | %-30s | %-16d " COLOR_BLUE "|" COLOR_RESET "\n",
               g_menu[i].id, g_menu[i].name, g_menu[i].initial_weight);
    }
    printf(COLOR_BLUE "+-------+--------------------------------+------------------+" COLOR_RESET "\n");
}

void print_status() {
    pthread_mutex_lock(&g_lock);
    
    char time_str[50];
    sprintf(time_str, "SYSTEM STATUS (Time: %d)", g_current_time);
    print_header(time_str);

    printf(COLOR_BOLD " WORKFORCE STATUS" COLOR_RESET "\n");
    print_divider();
    printf(COLOR_BLUE "|" COLOR_BOLD " %-8s | %-12s | %-33s " COLOR_RESET COLOR_BLUE "|" COLOR_RESET "\n", "Worker", "Status", "Activity");
    print_divider();

    for(int i=0; i<g_num_workers; i++) {
         if(g_workers[i].is_busy) {
             char activity[50];
             sprintf(activity, "Processing Order #%d", g_workers[i].current_order_id);
             printf(COLOR_BLUE "|" COLOR_RESET " " COLOR_CYAN "#%-7d" COLOR_RESET " | " COLOR_RED "%-12s" COLOR_RESET " | %-33s " COLOR_BLUE "|" COLOR_RESET "\n", 
                    g_workers[i].id, "BUSY", activity);
         } else {
             printf(COLOR_BLUE "|" COLOR_RESET " " COLOR_CYAN "#%-7d" COLOR_RESET " | " COLOR_GREEN "%-12s" COLOR_RESET " | %-33s " COLOR_BLUE "|" COLOR_RESET "\n", 
                    g_workers[i].id, "IDLE", "-");
         }
    }
    print_divider();

    printf("\n" COLOR_BOLD " ORDER QUEUE" COLOR_RESET "\n");
    print_divider();
    bool empty = true;
    for(int i=0; i<g_num_orders; i++) {
        if(g_orders[i].status == 0) {
            printf(COLOR_BLUE "|" COLOR_RESET " " COLOR_YELLOW "#%-4d" COLOR_RESET " %-25s (Priority: %-4d) " COLOR_BLUE "|" COLOR_RESET "\n", 
                   g_orders[i].id, g_orders[i].type->name, g_orders[i].current_weight);
            empty = false;
        }
    }
    if(empty) printf(COLOR_BLUE "|" COLOR_RESET " (No waiting orders)                                      " COLOR_BLUE "|" COLOR_RESET "\n");
    print_divider();

    pthread_mutex_unlock(&g_lock);
}

int main() {
    if (pthread_mutex_init(&g_lock, NULL) != 0) {
        printf(COLOR_RED "\n[CRITICAL] Mutex init failed" COLOR_RESET "\n");
        return 1;
    }

    setup_cafeteria();

    // Start Timer Thread
    printf(COLOR_BLUE "[SYSTEM] Starting background timer (1 sec = 1 min)..." COLOR_RESET "\n");
    pthread_t thread_id;
    if (pthread_create(&thread_id, NULL, timer_thread, NULL) != 0) {
        printf("Failed to create thread\n");
        return 1;
    }

    while(1) {
        printf("\n" COLOR_HEADER " ACTION " COLOR_RESET " (1)Order  (2)Finish  (3)Status  (4)Exit\n> ");
        int c;
        if(scanf("%d", &c) != 1) {
            while(getchar() != '\n');
            continue;
        }

        if(c==1) {
            display_menu();
            place_order();
        } else if(c==2) {
            worker_finish_job();
        } else if(c==3) {
            print_status();
        } else if(c==4) {
            g_running = false;
            pthread_join(thread_id, NULL); // Wait for timer to exit
            break;
        }
    }

    pthread_mutex_destroy(&g_lock);
    return 0;
}
