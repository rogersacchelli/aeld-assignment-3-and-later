#include "threading.h"
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>

// Optional: use these functions to add debug or error prints to your application
//#define DEBUG_LOG(msg,...)
#define DEBUG_LOG(msg,...) printf("threading: " msg "\n" , ##__VA_ARGS__)
#define ERROR_LOG(msg,...) printf("threading ERROR: " msg "\n" , ##__VA_ARGS__)

void* threadfunc(void* thread_param)
{

    // TODO: wait, obtain mutex, wait, release mutex as described by thread_data structure
    // hint: use a cast like the one below to obtain thread arguments from your parameter
    //struct thread_data* thread_func_args = (struct thread_data *) thread_param;

    struct thread_data* thread_func_args = (struct thread_data *) thread_param;
    
    DEBUG_LOG("thread_data arguments wait_to_obtain:%d | wait_to_release: %d", thread_func_args->wait_to_obtain_ms, thread_func_args->wait_to_release_ms);

    // Wait to get mutex
    usleep(1000 * thread_func_args->wait_to_obtain_ms);

    int rc = pthread_mutex_lock(thread_func_args->mutex);

    if (rc != 0) {
        ERROR_LOG("Failed to lock mutex"); 
	thread_func_args->thread_complete_success = false;
        return thread_param;
    }

    DEBUG_LOG("Obtained Mutex Lock");

    usleep(1000 * thread_func_args->wait_to_release_ms);

    rc = pthread_mutex_unlock(thread_func_args->mutex);
    if (rc !=0){
	    ERROR_LOG("Failed to unlock mutex");
            thread_func_args->thread_complete_success = false;
	    return thread_func_args;
    }    

    DEBUG_LOG("Releasing Mutex Lock");    

    thread_func_args->thread_complete_success = true;
    return thread_func_args;
}


bool start_thread_obtaining_mutex(pthread_t *thread, pthread_mutex_t *mutex,int wait_to_obtain_ms, int wait_to_release_ms)
{
    /**
     * TODO: allocate memory for thread_data, setup mutex and wait arguments, pass thread_data to created thread
     * using threadfunc() as entry point.
     *
     * return true if successful.
     *
     * See implementation details in threading.h file comment block
     */

    DEBUG_LOG("---------- thread_data ---------");
    // Allocate Memory for thread data
    struct thread_data *thread_data = malloc(sizeof(*thread_data));

    thread_data->mutex = mutex;
    thread_data->wait_to_obtain_ms = wait_to_obtain_ms;
    thread_data->wait_to_release_ms = wait_to_release_ms;
    thread_data->thread_complete_success = false;

    DEBUG_LOG("Allocated thread_data Memorty wait_to_obtain:%d | wait_to_release: %d", thread_data->wait_to_obtain_ms, thread_data->wait_to_release_ms);

    int rc = pthread_create(thread, NULL, threadfunc, thread_data);

    if (rc != 0){
	    ERROR_LOG("Fail to create thread");
	    free(thread_data);
	    return false;
    }
    
    return true;
}

