// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : IAmethystGitSourceControlWorker.h
//  Scope        : Amethyst Git Source Control
//  Description  : Defines the execution and cache publication contract for Git workers.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T02:44:21-03:00
//  Modification Date : 2026-12-27T23:08:12-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

// Copyright (c) 2014-2020 Sebastien Rombauts (sebastien.rombauts@gmail.com)
//
// Distributed under the MIT License (MIT) (See accompanying file LICENSE.txt
// or copy at http://opensource.org/licenses/MIT)

/**
 * @file IAmethystGitSourceControlWorker.h
 * @brief Defines the execution and cache publication contract for Git workers.
 */

#pragma once

#include "Templates/SharedPointer.h"

class IAmethystGitSourceControlWorker
{
public:
	/**
	 * Name describing the work that this worker does. Used for factory method hookup.
	 */
	virtual FName GetName() const = 0;

	/**
	 * @brief Execute the operation on a worker thread.
	 *
	 * @param[in] InCommand Operation context that collects file states, messages and completion status.
	 * @return True if the requested operation succeeded.
	 */
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) = 0;

	/**
	 * Updates the state of any items after completion (if necessary). This is always executed on the main thread.
	 * @return true if states were updated
	 */
	virtual bool UpdateStates() const = 0;
};
