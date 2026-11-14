/*=============================================================================
	RenderChoice.h: which renderer a run starts with, and a chosen one kept for the next run.
=============================================================================*/

#ifndef __RENDERCHOICE_H__
#define __RENDERCHOICE_H__

/**
 * Chooses the renderer of a game run before the settings and the renderer start: a switch on the command line,
 * else the choice an earlier run kept in the engine ini, else the build's default.
 *
 * @param	DefaultDevice	the name of the renderer this build starts without a switch
 */
void ufrontSelectRenderDevice( const TCHAR* DefaultDevice );

/** Keeps a renderer chosen by a switch for the next run; called once the engine has started with it. */
void ufrontPersistRenderChoice();

#endif
