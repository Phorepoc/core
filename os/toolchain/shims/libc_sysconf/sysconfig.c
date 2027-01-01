/*
* Copyright (c) 1998-2009 Nokia Corporation and/or its subsidiary(-ies).
* All rights reserved.
* This component and the accompanying materials are made available
* under the terms of "Eclipse Public License v1.0"
* which accompanies this distribution, and is available
* at the URL "http://www.eclipse.org/legal/epl-v10.html".
*
* Initial Contributors:
* Nokia Corporation - initial contribution.
*
* Contributors:
* The Phorepoc Authors - the number of processors and, on LP64, of pages of RAM (hardware.cpp).
*
* Description:
*
*/


// connectors for re-entrant system calls

#include <sys/param.h>
#include <sys/time.h>
#include <sys/sysctl.h>
#include <sys/resource.h>
#include <sys/socket.h>

#include <errno.h>
#include <limits.h>
#include <paths.h>
#include <pthread.h>		/* we just need the limits */
#include <time.h>
#include <unistd.h>


#define PHE_SC_PHYS_PAGES 121		/* _SC_PHYS_PAGES of the SDK's <unistd.h> */
long phe_processors(int online);
long phe_ram_pages(void);

EXPORT_C long
sysconf(int name)

{
	long retval = 0 ;

	switch (name)
	{
		case _SC_NPROCESSORS_CONF :
		case _SC_NPROCESSORS_ONLN :
			return phe_processors(name == _SC_NPROCESSORS_ONLN) ;
#ifdef __LP64__
		case PHE_SC_PHYS_PAGES :
			return phe_ram_pages() ;
#endif
		case -1:
			{
			retval = -1 ;
			errno = EINVAL ;
			break ;
			}
	    case _SC_ARG_MAX:
	    	{
	    	retval =   20 ; //KMaxArgC ;
		    break;
	    	}

	    case _SC_CLK_TCK:
	       	{
	       	retval = CLK_TCK ;
		    break ;
	       	}

		case _SC_OPEN_MAX:
			{
			retval =  OPEN_MAX ;
		    break ;
			}

		case _SC_JOB_CONTROL :
			{
			retval =  1 ;
		    break ;
			}


	    case _SC_IOV_MAX :
	    	{
	    	 retval = IOV_MAX ;
	    	 break ;
	    	}

		case _SC_SAVED_IDS  :
			{
			retval =  -1 ;
		    break ;
			}

	    case _SC_NGROUPS_MAX :           //Suplimentary groups not supported
        case _SC_CHILD_MAX	:            //Needs imp of getrlimit
        	{
        	errno  = ENOSYS ;
            retval =  -1 ;
            break ;
        	}

		case _SC_2_C_DEV :   //c99, yac lex utilities are not there
		case _SC_2_C_BIND :
		case _SC_2_FORT_DEV: //  FORTAN development utilities not supported
		case _SC_2_FORT_RUN :// FORTAN Run time utilities not supported
		case _SC_2_UPE :  //User portability not supported
		case _SC_2_CHAR_TERM : //as UPE is not supported
		case _SC_2_SW_DEV:    //utilities such as nm and strip are not supported
		case _SC_2_LOCALEDEF ://No support for supports  Locale Creation Utilities option
			{
			retval = -1 ;
			break ;
			}

		case _SC_PAGESIZE :
			{
			 retval = getpagesize() ;
			 break ;
			}

        default :
        	{
        	errno = ENOSYS ;
            retval =  -1 ;
            break ;
        	}
	}

	return retval ;
}
