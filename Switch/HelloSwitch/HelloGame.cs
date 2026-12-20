using System;
using Microsoft.Xna.Framework;
using Microsoft.Xna.Framework.Graphics;
using Microsoft.Xna.Framework.Input;
using Microsoft.Xna.Framework.Input.Touch;

namespace HelloSwitch
{
    // Bring-up test for the Switch port: proves that MonoGame starts, renders with OpenGL,
    // reads the gamepad and touch screen, and exits cleanly.
    //  - The background cycles through colours (rendering + timing work).
    //  - A white square follows the left stick, or your finger in handheld mode (input works).
    //  - Hold A to turn the background red. Press + (Start) to quit.
    public class HelloGame : Game
    {
        private readonly GraphicsDeviceManager mGraphics;
        private SpriteBatch mSpriteBatch;
        private Texture2D mPixel;
        private Vector2 mCursor = new Vector2(640, 360);

        public HelloGame()
        {
            mGraphics = new GraphicsDeviceManager(this)
            {
                PreferredBackBufferWidth = 1280,
                PreferredBackBufferHeight = 720,
                IsFullScreen = true,
                SynchronizeWithVerticalRetrace = true,
            };
            IsFixedTimeStep = false;
        }

        protected override void Initialize()
        {
            Console.WriteLine("HelloSwitch: Initialize, adapter " + GraphicsAdapter.DefaultAdapter.Description);
            base.Initialize();
        }

        protected override void LoadContent()
        {
            mSpriteBatch = new SpriteBatch(GraphicsDevice);
            mPixel = new Texture2D(GraphicsDevice, 1, 1);
            mPixel.SetData(new[] { Color.White });
            Console.WriteLine("HelloSwitch: LoadContent, back buffer " +
                GraphicsDevice.PresentationParameters.BackBufferWidth + "x" +
                GraphicsDevice.PresentationParameters.BackBufferHeight);
        }

        protected override void Update(GameTime gameTime)
        {
            GamePadState pad = GamePad.GetState(PlayerIndex.One);
            if (pad.Buttons.Start == ButtonState.Pressed || Keyboard.GetState().IsKeyDown(Keys.Escape))
                Exit();

            float dt = (float)gameTime.ElapsedGameTime.TotalSeconds;
            mCursor += new Vector2(pad.ThumbSticks.Left.X, -pad.ThumbSticks.Left.Y) * 600f * dt;

            foreach (TouchLocation touch in TouchPanel.GetState())
                mCursor = touch.Position;

            mCursor = Vector2.Clamp(mCursor, Vector2.Zero,
                new Vector2(GraphicsDevice.Viewport.Width, GraphicsDevice.Viewport.Height));

            base.Update(gameTime);
        }

        protected override void Draw(GameTime gameTime)
        {
            Color background;
            if (GamePad.GetState(PlayerIndex.One).Buttons.A == ButtonState.Pressed)
            {
                background = Color.Red;
            }
            else
            {
                float t = (float)gameTime.TotalGameTime.TotalSeconds;
                background = new Color(
                    0.5f + 0.5f * MathF.Sin(t),
                    0.5f + 0.5f * MathF.Sin(t + 2.094f),
                    0.5f + 0.5f * MathF.Sin(t + 4.188f));
            }

            GraphicsDevice.Clear(background);
            mSpriteBatch.Begin();
            mSpriteBatch.Draw(mPixel, new Rectangle((int)mCursor.X - 24, (int)mCursor.Y - 24, 48, 48), Color.White);
            mSpriteBatch.End();

            base.Draw(gameTime);
        }
    }

    public static class Program
    {
        public static void Main()
        {
            Console.WriteLine("HelloSwitch: starting");
            using (var game = new HelloGame())
                game.Run();
            Console.WriteLine("HelloSwitch: exited");
        }
    }
}
